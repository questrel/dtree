#pragma once
/**
 * @file re_interval.h
 * @brief Regular expressions over bytes, and whether one can match inside a range
 *
 *   nfa n = regex_to_nfa(pattern);            // throws on an invalid pattern
 *   nfa_match(n, s)                           // the whole string matches
 *   nfa_search(n, s)                          // some substring matches
 *   nfa_intersects_interval(n, lo, hi, ...)   // false only if NO string in the
 *                                             // range matches the whole pattern
 *
 * Syntax: JavaScript (ES2018) patterns plus POSIX bracket classes, over bytes
 * with ASCII classes; `.` excludes only newline. POSIX basic, extended, grep
 * and egrep can be selected with the std::regex syntax options.
 *
 * Matching runs a set of automaton states along the string: linear in its length,
 * except that look-aheads rerun from each position and back-references need
 * backtracking. Both work under limits; past one, std::runtime_error is thrown.
 * With back-references that means a repetition over a few hundred bytes.
 */

#include <algorithm>
#include <bitset>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qtl {
namespace rx {

using byteset = std::bitset<256>;
constexpr int max_nesting = 200;       // groups inside groups
constexpr int max_count = 100000;      // {n,m}
constexpr size_t max_program = 50000;  // compiled instructions, all lookarounds included

inline bool is_word(unsigned char c){
  return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_';
}

// ---- syntax tree ------------------------------------------------------------
struct node {
  enum kind { SET, CAT, ALT, REPEAT, GROUP, BACKREF, LOOK, BOL, EOL, WORDB } t;
  byteset set;                              // SET
  std::vector<std::shared_ptr<node>> kids;  // CAT, ALT; one child for REPEAT, GROUP, LOOK
  int min = 0, max = -1;                    // REPEAT; max<0: unbounded
  bool lazy = false;                        // REPEAT
  int group = -1;                           // GROUP, BACKREF (capture number, from 1)
  bool negate = false;                      // LOOK, WORDB
  bool behind = false;                      // LOOK
  int program = -1;                         // LOOK: its compiled form
  explicit node(kind k) : t(k) {}
};
using tree = std::shared_ptr<node>;

class parser {
  const std::string &s;
  size_t i = 0;
  bool basic = false;       // POSIX basic: \( \) \{ \} are special, ( ) { } + ? | are not
  bool newline_or = false;  // grep, egrep: newline separates alternatives
  bool dotall = false;      // (?s)
  int depth = 0;
  int highest_ref = 0;

  [[noreturn]] void error(const std::string &what) const {
    throw std::invalid_argument("regex: " + what + " at offset " + std::to_string(i));
  }
  bool more() const { return i < s.size(); }
  char peek(size_t k = 0) const { return i+k < s.size() ? s[i+k] : '\0'; }
  bool eat(const char *t){
    const size_t n = std::char_traits<char>::length(t);
    if( s.compare(i, n, t) != 0 ) return false;
    i += n;
    return true;
  }
  static tree make(node::kind k){ return std::make_shared<node>(k); }
  static tree set_node(const byteset &b){ tree t = make(node::SET); t->set = b; return t; }
  static tree literal(unsigned char c){ byteset b; b.set(c); return set_node(b); }

  static byteset range_set(unsigned char lo, unsigned char hi){
    byteset b;
    for( int c=lo; c<=hi; ++c ) b.set(c);
    return b;
  }
  static byteset named_set(const std::string &name, bool &known){
    byteset b;
    known = true;
    const byteset digit = range_set('0','9'), lower = range_set('a','z'), upper = range_set('A','Z');
    byteset space;
    for( char c : {' ','\t','\n','\v','\f','\r'} ) space.set((unsigned char)c);
    if( name=="digit" || name=="d" ) return digit;
    if( name=="lower" ) return lower;
    if( name=="upper" ) return upper;
    if( name=="alpha" ) return lower|upper;
    if( name=="alnum" ) return lower|upper|digit;
    if( name=="w" || name=="word" ){ b = lower|upper|digit; b.set('_'); return b; }
    if( name=="space" || name=="s" ) return space;
    if( name=="blank" ){ b.set(' '); b.set('\t'); return b; }
    if( name=="xdigit" ) return digit|range_set('a','f')|range_set('A','F');
    if( name=="cntrl" ){ b = range_set(0,31); b.set(127); return b; }
    if( name=="print" ) return range_set(32,126);
    if( name=="graph" ) return range_set(33,126);
    if( name=="punct" ) return range_set(33,126) & ~(lower|upper|digit);
    known = false;
    return b;
  }
  // \d \w \s and their complements
  static bool class_escape(char c, byteset &out){
    bool known;
    switch( c ){
    case 'd': case 'w': case 's': out = named_set(std::string(1,c), known); return true;
    case 'D': case 'W': case 'S': out = ~named_set(std::string(1,(char)(c-'A'+'a')), known); return true;
    default: return false;
    }
  }
  int hex_digit(char c) const {
    if( c>='0' && c<='9' ) return c-'0';
    if( c>='a' && c<='f' ) return c-'a'+10;
    if( c>='A' && c<='F' ) return c-'A'+10;
    return -1;
  }
  // a single character written as an escape; i is just past the backslash
  unsigned char char_escape(){
    if( !more() ) error("trailing backslash");
    const char c = s[i++];
    switch( c ){
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case 'f': return '\f';
    case 'v': return '\v';
    case '0': return '\0';
    case 'x': {
      const int a = hex_digit(peek()), b = hex_digit(peek(1));
      if( a<0 || b<0 ) return 'x';
      i += 2;
      return (unsigned char)(a*16+b);
    }
    default: return (unsigned char)c;
    }
  }

  tree bracket(){ // i is just past '['
    byteset b;
    const bool negate = eat("^");
    for(;;){
      if( !more() ) error("unterminated [");
      if( eat("]") ) break;
      byteset item;
      int lo = -1;
      if( peek()=='[' && peek(1)==':' ){
        const size_t end = s.find(":]", i+2);
        if( end==std::string::npos ) error("unterminated [:");
        bool known;
        item = named_set(s.substr(i+2, end-i-2), known);
        if( !known ) error("unknown character class");
        i = end+2;
      }else if( eat("\\") ){
        if( class_escape(peek(), item) ){ ++i; }
        else if( eat("b") ){ lo = '\b'; }
        else{ lo = char_escape(); }
      }else{
        lo = (unsigned char)s[i++];
      }
      if( lo>=0 && peek()=='-' && peek(1)!=']' && i+1<s.size() ){
        ++i;
        int hi;
        if( eat("\\") ){
          byteset unused;
          if( class_escape(peek(), unused) ) error("class as range end");
          hi = char_escape();
        }else{
          hi = (unsigned char)s[i++];
        }
        if( hi<lo ) error("range out of order");
        item = range_set((unsigned char)lo, (unsigned char)hi);
      }else if( lo>=0 ){
        item.set(lo);
      }
      b |= item;
    }
    return set_node(negate ? ~b : b);
  }

  tree group(){ // i is just past the opening parenthesis
    if( ++depth > max_nesting ) error("nested too deeply");
    tree t;
    bool look = false, behind = false, negate = false, capture = true;
    if( !basic && peek()=='?' ){
      capture = false;
      if( eat("?:") ){}
      else if( eat("?=") ){ look = true; }
      else if( eat("?!") ){ look = negate = true; }
      else if( eat("?<=") ){ look = behind = true; }
      else if( eat("?<!") ){ look = behind = negate = true; }
      else if( eat("?<") ){
        const size_t end = s.find('>', i);
        if( end==std::string::npos || end==i ) error("bad group name");
        names[s.substr(i, end-i)] = groups+1;
        i = end+1;
        capture = true;
      }else if( eat("?s)") ){
        dotall = true;
        --depth;
        return make(node::CAT); // matches the empty string
      }else{
        error("unknown (? group");
      }
    }
    const int number = capture ? ++groups : -1;
    tree body = alternation();
    if( !(basic ? eat("\\)") : eat(")")) ) error("missing )");
    --depth;
    if( look ){
      t = make(node::LOOK);
      t->behind = behind;
      t->negate = negate;
    }else if( capture ){
      t = make(node::GROUP);
      t->group = number;
    }else{
      return body;
    }
    t->kids.push_back(body);
    return t;
  }

  tree escape(){ // i is just past the backslash
    if( !more() ) error("trailing backslash");
    const char c = peek();
    byteset b;
    if( class_escape(c, b) ){ ++i; return set_node(b); }
    if( c=='b' || c=='B' ){ ++i; tree t = make(node::WORDB); t->negate = c=='B'; return t; }
    if( c>='1' && c<='9' ){
      ++i;
      tree t = make(node::BACKREF);
      t->group = c-'0';
      highest_ref = std::max(highest_ref, t->group);
      return t;
    }
    if( c=='k' && peek(1)=='<' ){
      const size_t end = s.find('>', i+2);
      if( end==std::string::npos ) error("bad back-reference name");
      const auto at = names.find(s.substr(i+2, end-i-2));
      if( at==names.end() ) error("unknown group name");
      i = end+1;
      tree t = make(node::BACKREF);
      t->group = at->second;
      return t;
    }
    return literal(char_escape());
  }

  tree atom(bool first){
    const char c = s[i];
    if( basic && c=='\\' && (peek(1)=='(' ) ){ i += 2; return group(); }
    ++i;
    switch( c ){
    case '.': { byteset b; b.set(); if( !dotall ) b.reset('\n'); return set_node(b); }
    case '[': return bracket();
    case '\\': return escape();
    case '^': return make(node::BOL);
    case '$': return make(node::EOL);
    case '(': if( !basic ) return group(); return literal(c);
    case '*': if( basic && first ) return literal(c); error("nothing to repeat");
    case '+': case '?': if( basic ) return literal(c); error("nothing to repeat");
    case '{': {
      int lo, hi;
      --i;
      if( !basic && braces(lo, hi) ) error("nothing to repeat");
      ++i;
      return literal(c);
    }
    default: return literal((unsigned char)c);
    }
  }

  bool number(int &out){
    if( !(peek()>='0' && peek()<='9') ) return false;
    long v = 0;
    while( peek()>='0' && peek()<='9' ){
      v = v*10 + (s[i++]-'0');
      if( v>max_count ) error("repetition count too large");
    }
    out = (int)v;
    return true;
  }
  // {n} {n,} {n,m} (in basic syntax, with backslashes); otherwise leaves i alone
  bool braces(int &lo, int &hi){
    const size_t at = i;
    if( !(basic ? eat("\\{") : eat("{")) || !number(lo) ){ i = at; return false; }
    hi = lo;
    if( eat(",") && !number(hi) ) hi = -1;
    if( !(basic ? eat("\\}") : eat("}")) ){ i = at; return false; }
    if( hi>=0 && hi<lo ) error("repetition bounds out of order");
    return true;
  }

  bool quantifier(int &lo, int &hi){
    if( eat("*") ){ lo = 0; hi = -1; return true; }
    if( !basic && eat("+") ){ lo = 1; hi = -1; return true; }
    if( !basic && eat("?") ){ lo = 0; hi = 1; return true; }
    return braces(lo, hi);
  }

  tree sequence(){
    tree seq = make(node::CAT);
    while( more() ){
      if( basic ? (peek()=='\\' && peek(1)==')') : (peek()=='|' || peek()==')') ) break;
      if( newline_or && peek()=='\n' ) break;
      tree a = atom(seq->kids.empty());
      int lo, hi;
      if( quantifier(lo, hi) ){
        if( a->t==node::BOL || a->t==node::EOL || a->t==node::WORDB || a->t==node::LOOK ) error("nothing to repeat");
        tree r = make(node::REPEAT);
        r->min = lo;
        r->max = hi;
        if( !basic ) r->lazy = eat("?");
        r->kids.push_back(a);
        a = r;
        if( quantifier(lo, hi) ) error("nothing to repeat");
      }
      seq->kids.push_back(a);
    }
    return seq;
  }

  tree alternation(){
    tree first = sequence(), alt;
    while( (!basic && eat("|")) || (newline_or && eat("\n")) ){
      if( !alt ){ alt = make(node::ALT); alt->kids.push_back(first); }
      alt->kids.push_back(sequence());
    }
    return alt ? alt : first;
  }

public:
  int groups = 0;
  std::map<std::string,int> names;

  parser(const std::string &pattern, std::regex_constants::syntax_option_type opt) : s(pattern) {
    basic = opt==std::regex::basic || opt==std::regex::grep;
    newline_or = opt==std::regex::grep || opt==std::regex::egrep;
  }
  tree parse(){
    if( s.size() > max_program ) error("pattern too long");
    tree t = alternation();
    if( more() ) error("unmatched )");
    if( highest_ref > groups ) error("back-reference to a missing group");
    return t;
  }
};

// ---- compiled automaton ------------------------------------------------------
struct instruction {
  enum kind { CHAR, SPLIT, JUMP, BOL, EOL, WORDB, LOOK, MATCH } t;
  int x = 0, y = 0;            // successors (CHAR and assertions continue at x)
  byteset set;                 // CHAR
  bool negate = false;         // WORDB
  const node *look = nullptr;  // LOOK
};
using program = std::vector<instruction>;

struct compiled {
  tree root;
  std::vector<program> programs;  // [0]: the pattern; the rest: lookaround bodies
  int groups = 0;
  bool backrefs = false;          // needs backtracking
  bool lookaround = false;
  size_t size = 0;
};

class compiler {
  compiled &c;
  int emit(program &p, instruction::kind k){
    if( ++c.size > max_program ) throw std::invalid_argument("regex: pattern too large");
    instruction in;
    in.t = k;
    p.push_back(in);
    const int at = (int)p.size()-1;
    p[at].x = at+1;
    return at;
  }
  // append code for n; control falls through to the next instruction
  void code(program &p, node &n){
    switch( n.t ){
    case node::SET: { const int a = emit(p, instruction::CHAR); p[a].set = n.set; } break;
    case node::CAT: for( auto &k : n.kids ) code(p, *k); break;
    case node::GROUP: code(p, *n.kids[0]); break;
    case node::ALT: {
      std::vector<int> ends;
      for( size_t k=0; k<n.kids.size(); ++k ){
        if( k+1<n.kids.size() ){
          const int split = emit(p, instruction::SPLIT);
          code(p, *n.kids[k]);
          ends.push_back(emit(p, instruction::JUMP));
          p[split].y = (int)p.size();
        }else{
          code(p, *n.kids[k]);
        }
      }
      for( int e : ends ) p[e].x = (int)p.size();
    } break;
    case node::REPEAT: { // every copy is new code: copies never share states
      for( int k=0; k<n.min; ++k ){
        const size_t before = c.size;
        code(p, *n.kids[0]);
        if( c.size==before ) break; // empty body
      }
      if( n.max<0 ){
        const int split = emit(p, instruction::SPLIT);
        code(p, *n.kids[0]);
        const int back = emit(p, instruction::JUMP);
        p[back].x = split;
        p[split].y = (int)p.size();
      }else{
        std::vector<int> splits;
        for( int k=n.min; k<n.max; ++k ){
          splits.push_back(emit(p, instruction::SPLIT));
          code(p, *n.kids[0]);
        }
        for( int sp : splits ) p[sp].y = (int)p.size();
      }
    } break;
    case node::BACKREF: { // the automaton over-approximates it by "any string"
      c.backrefs = true;
      const int split = emit(p, instruction::SPLIT);
      const int any = emit(p, instruction::CHAR);
      p[any].set.set();
      p[any].x = split;
      p[split].y = (int)p.size();
    } break;
    case node::LOOK: {
      c.lookaround = true;
      if( n.program<0 ){ // one program per lookaround, however often it is repeated
        program body;
        code(body, *n.kids[0]);
        emit(body, instruction::MATCH);
        n.program = (int)c.programs.size();
        c.programs.push_back(std::move(body));
      }
      const int a = emit(p, instruction::LOOK);
      p[a].look = &n;
    } break;
    case node::BOL: emit(p, instruction::BOL); break;
    case node::EOL: emit(p, instruction::EOL); break;
    case node::WORDB: { const int a = emit(p, instruction::WORDB); p[a].negate = n.negate; } break;
    }
  }
public:
  explicit compiler(compiled &out) : c(out) {
    c.programs.emplace_back();
    program main;
    code(main, *c.root);
    emit(main, instruction::MATCH);
    c.programs[0] = std::move(main);
  }
};

// What a position looks like: the bytes on either side (-1: none) and how to
// judge a lookaround there.
struct position {
  int before, after;
  std::function<bool(const node&)> look;
};

// All instructions reachable from `from` without consuming, at position `at`.
inline std::vector<int> closure(const program &p, const std::vector<int> &from, const position &at){
  std::vector<char> seen(p.size(), 0);
  std::vector<int> todo(from), out;
  while( !todo.empty() ){
    const int pc = todo.back();
    todo.pop_back();
    if( seen[pc] ) continue;
    seen[pc] = 1;
    const instruction &in = p[pc];
    bool pass = false;
    switch( in.t ){
    case instruction::CHAR: case instruction::MATCH: out.push_back(pc); break;
    case instruction::SPLIT: todo.push_back(in.y); todo.push_back(in.x); break;
    case instruction::JUMP: pass = true; break;
    case instruction::BOL: pass = at.before<0; break;
    case instruction::EOL: pass = at.after<0; break;
    case instruction::WORDB: {
      const bool a = at.before>=0 && is_word((unsigned char)at.before);
      const bool b = at.after>=0 && is_word((unsigned char)at.after);
      pass = (a!=b) != in.negate;
    } break;
    case instruction::LOOK: pass = at.look(*in.look); break;
    }
    if( pass ) todo.push_back(in.x);
  }
  return out;
}

inline std::vector<int> step(const program &p, const std::vector<int> &states, unsigned char c){
  std::vector<int> out;
  for( int pc : states ){
    if( p[pc].t==instruction::CHAR && p[pc].set[c] ) out.push_back(p[pc].x);
  }
  return out;
}

inline bool accepts(const program &p, const std::vector<int> &states){
  return std::any_of(states.begin(), states.end(), [&](int pc){ return p[pc].t==instruction::MATCH; });
}

// One match of one subject. Look-behinds are worked out for every position in a
// single pass and remembered. Look-aheads run from each position they are asked
// at, which can add up to quadratic work, so lookaround work is limited.
struct subject {
  const compiled &c;
  const std::string &s;
  std::map<int, std::vector<char>> behind; // program -> does it end at position i?
  long work = 0;
  static constexpr long work_limit = 5000000;
};

inline bool lookaround_holds(subject &on, const node &n, size_t i);

// Run program `which` from `start`, calling ended(i) wherever a match ends;
// stops with true when ended does. unanchored: a match may also start later.
inline bool run(subject &on, int which, size_t start, bool unanchored, const std::function<bool(size_t)> &ended){
  const program &p = on.c.programs[which];
  const std::string &s = on.s;
  std::vector<int> states{0};
  for( size_t i=start; i<=s.size(); ++i ){
    if( which>0 && (on.work += (long)p.size()) > subject::work_limit ){
      throw std::runtime_error("regex: lookaround search too large");
    }
    if( unanchored && i>start ) states.push_back(0);
    const position at{ i ? (unsigned char)s[i-1] : -1, i<s.size() ? (unsigned char)s[i] : -1,
                       [&](const node &n){ return lookaround_holds(on, n, i); } };
    const std::vector<int> now = closure(p, states, at);
    if( accepts(p, now) && ended(i) ) return true;
    if( i==s.size() ) break;
    states = step(p, now, (unsigned char)s[i]);
    if( states.empty() && !unanchored ) break;
  }
  return false;
}

inline bool lookaround_holds(subject &on, const node &n, size_t i){
  bool found = false;
  if( n.behind ){ // some substring ending here
    auto at = on.behind.find(n.program);
    if( at==on.behind.end() ){
      std::vector<char> ends(on.s.size()+1, 0);
      run(on, n.program, 0, true, [&](size_t e){ ends[e] = 1; return false; });
      at = on.behind.emplace(n.program, std::move(ends)).first;
    }
    found = at->second[i];
  }else{
    found = run(on, n.program, i, false, [](size_t){ return true; });
  }
  return found != n.negate;
}

// ---- backtracking, for back-references only ---------------------------------
class backtracker {
  using cont = std::function<bool(size_t)>;
  const std::string &s;
  std::vector<std::pair<long,long>> captures;
  long steps = 0;
  int depth = 0;

  bool word_at(size_t i) const { return i<s.size() && is_word((unsigned char)s[i]); }

  bool sequence(const node &n, size_t k, size_t pos, const cont &then){
    if( k==n.kids.size() ) return then(pos);
    return match(*n.kids[k], pos, [&](size_t e){ return sequence(n, k+1, e, then); });
  }
  bool repeat(const node &n, int count, size_t pos, const cont &then){
    auto again = [&](){
      if( n.max>=0 && count>=n.max ) return false;
      const auto saved = captures;
      clear_captures(*n.kids[0]); // each iteration starts with its groups unset
      const bool ok = match(*n.kids[0], pos, [&](size_t e){
        if( e==pos && count>=n.min ) return false; // no progress
        return repeat(n, count+1, e, then);
      });
      if( !ok ) captures = saved;
      return ok;
    };
    if( count<n.min ) return again();
    if( n.lazy ) return then(pos) || again();
    return again() || then(pos);
  }
  void clear_captures(const node &n){
    if( n.t==node::GROUP ) captures[n.group] = {-1,-1};
    for( auto &k : n.kids ) clear_captures(*k);
  }

public:
  backtracker(const std::string &subject, int groups) : s(subject), captures(groups+1, {-1,-1}) {}

  bool match(const node &n, size_t pos, const cont &then){
    // the depth limit protects the native stack
    if( ++steps > 500000 || depth > 1000 ) throw std::runtime_error("regex: back-reference search too large");
    ++depth;
    bool ok = false;
    switch( n.t ){
    case node::SET: ok = pos<s.size() && n.set[(unsigned char)s[pos]] && then(pos+1); break;
    case node::CAT: ok = sequence(n, 0, pos, then); break;
    case node::ALT:
      for( auto &k : n.kids ){ if( (ok = match(*k, pos, then)) ) break; }
      break;
    case node::GROUP:
      ok = match(*n.kids[0], pos, [&](size_t e){
        const auto old = captures[n.group];
        captures[n.group] = {(long)pos, (long)e};
        if( then(e) ) return true;
        captures[n.group] = old;
        return false;
      });
      break;
    case node::BACKREF: {
      const auto [a, b] = captures[n.group];
      if( a<0 ){ ok = then(pos); break; } // an unset group matches the empty string
      const size_t len = (size_t)(b-a);
      ok = pos+len<=s.size() && s.compare(pos, len, s, (size_t)a, len)==0 && then(pos+len);
    } break;
    case node::REPEAT: ok = repeat(n, 0, pos, then); break;
    case node::LOOK: {
      const auto saved = captures;
      bool found = false;
      if( n.behind ){
        for( size_t j=pos+1; j-- > 0 && !found; ) found = match(*n.kids[0], j, [&](size_t e){ return e==pos; });
      }else{
        found = match(*n.kids[0], pos, [](size_t){ return true; });
      }
      if( n.negate || !found ) captures = saved;
      ok = found!=n.negate && then(pos);
      if( !ok ) captures = saved;
    } break;
    case node::BOL: ok = pos==0 && then(pos); break;
    case node::EOL: ok = pos==s.size() && then(pos); break;
    case node::WORDB: ok = ((pos>0 && word_at(pos-1)) != word_at(pos)) != n.negate && then(pos); break;
    }
    --depth;
    return ok;
  }
};

// ---- is there a matching string inside a range? -----------------------------
// Depth-first over prefixes, following the automaton. Only prefixes of a bound
// need the string itself; any other live prefix lies strictly inside the range,
// so from there only the automaton matters. Lookarounds are assumed to hold and
// back-references to match anything, which can only add matches: a "no" stands.
class range_search {
  const program &p;
  const std::string &lo, &hi;
  const bool lo_closed, hi_closed, hi_unbounded;
  std::set<std::pair<std::vector<int>, bool>> seen; // (states, previous byte is a word byte)
  static constexpr size_t budget = 2000;

  static position between(int before, int after){
    return position{before, after, [](const node&){ return true; }};
  }
  bool in_range(const std::string &w) const {
    if( lo_closed ? w<lo : w<=lo ) return false;
    return hi_unbounded || (hi_closed ? w<=hi : w<hi);
  }
  // successors of `states` for each byte; the closure depends on the byte only
  // through whether it is a word byte
  void successors(const std::vector<int> &states, int before,
                  const std::function<bool(int, std::vector<int>)> &f){
    const std::vector<int> word = closure(p, states, between(before, 'a'));
    const std::vector<int> other = closure(p, states, between(before, ' '));
    for( int c=0; c<256; ++c ){
      std::vector<int> next = step(p, is_word((unsigned char)c) ? word : other, (unsigned char)c);
      if( next.empty() ) continue;
      std::sort(next.begin(), next.end());
      if( !f(c, std::move(next)) ) return;
    }
  }
  // can a match be completed from here at all?
  bool reachable(std::vector<int> states, int before){
    std::vector<std::pair<std::vector<int>, int>> todo{{std::move(states), before}};
    while( !todo.empty() ){
      auto [now, prev] = std::move(todo.back());
      todo.pop_back();
      if( !seen.insert({now, prev>=0 && is_word((unsigned char)prev)}).second ) continue;
      if( seen.size()>budget ) return true; // cannot rule it out
      if( accepts(p, closure(p, now, between(prev, -1))) ) return true;
      successors(now, prev, [&](int c, std::vector<int> next){ todo.push_back({std::move(next), c}); return true; });
    }
    return false;
  }

public:
  range_search(const program &prog, const std::string &l, const std::string &h, bool lc, bool hc)
    : p(prog), lo(l), hi(h), lo_closed(lc), hi_closed(hc), hi_unbounded(h.empty() && !hc) {}

  bool may_match(){
    // a wrapping range is not handled: it cannot be ruled out
    if( !hi_unbounded && hi<lo ) return true;
    struct item { std::string prefix; std::vector<int> states; int before; };
    std::vector<item> todo{{"", {0}, -1}};
    while( !todo.empty() ){
      item at = std::move(todo.back());
      todo.pop_back();
      if( in_range(at.prefix) && accepts(p, closure(p, at.states, between(at.before, -1))) ) return true;
      bool found = false;
      successors(at.states, at.before, [&](int c, std::vector<int> next){
        std::string w = at.prefix + (char)c;
        const bool along_lo = w.size()<=lo.size() && lo.compare(0, w.size(), w)==0;
        const bool along_hi = !hi_unbounded && w.size()<=hi.size() && hi.compare(0, w.size(), w)==0;
        if( along_lo || along_hi ){
          todo.push_back({std::move(w), std::move(next), c});
        }else if( w>lo && (hi_unbounded || w<hi) ){
          found = reachable(std::move(next), c);
        }
        return !found;
      });
      if( found ) return true;
    }
    return false;
  }
};

} // namespace rx

// A compiled pattern. Copies share the compiled form.
struct nfa {
  std::shared_ptr<const rx::compiled> c;
};

inline nfa regex_to_nfa(const std::string &re, std::regex_constants::syntax_option_type opt){
  auto c = std::make_shared<rx::compiled>();
  rx::parser p(re, opt);
  c->root = p.parse();
  c->groups = p.groups;
  rx::compiler build(*c);
  return nfa{c};
}

inline nfa regex_to_nfa(const std::string &re){
  return regex_to_nfa(re, std::regex::ECMAScript);
}

// The whole of str matches.
inline bool nfa_match(const nfa &n, const std::string &str){
  if( !n.c ) return false;
  if( n.c->backrefs ){
    rx::backtracker b(str, n.c->groups);
    return b.match(*n.c->root, 0, [&](size_t e){ return e==str.size(); });
  }
  rx::subject on{*n.c, str, {}, 0};
  return rx::run(on, 0, 0, false, [&](size_t e){ return e==str.size(); });
}

// Some substring of str matches.
inline bool nfa_search(const nfa &n, const std::string &str){
  if( !n.c ) return false;
  if( n.c->backrefs ){
    for( size_t start=0; start<=str.size(); ++start ){
      rx::backtracker b(str, n.c->groups);
      if( b.match(*n.c->root, start, [](size_t){ return true; }) ) return true;
    }
    return false;
  }
  rx::subject on{*n.c, str, {}, 0};
  return rx::run(on, 0, 0, true, [](size_t){ return true; });
}

// false: no string in the range matches the whole pattern. true: one may.
// An empty hi with hi_closed false means no upper bound; lo "" closed means no
// lower bound.
inline bool nfa_intersects_interval(const nfa &n, const std::string &lo, const std::string &hi,
                                    bool lo_closed = true, bool hi_closed = false){
  if( !n.c ) return true;
  rx::range_search search(n.c->programs[0], lo, hi, lo_closed, hi_closed);
  return search.may_match();
}

// For [lo, hi): false if nothing can match, true if something does, nullopt if
// it cannot be told (lookarounds, back-references, or an invalid pattern).
inline std::optional<bool> regex_intersects_interval(const std::string &re, const std::string &lo, const std::string &hi,
                                                     std::regex_constants::syntax_option_type opt){
  try{
    const nfa n = regex_to_nfa(re, opt);
    if( !nfa_intersects_interval(n, lo, hi) ) return false;
    if( n.c->backrefs || n.c->lookaround ) return std::nullopt;
    return true;
  }catch( const std::exception & ){
    return std::nullopt;
  }
}

inline std::optional<bool> regex_intersects_interval(const std::string &re, const std::string &lo, const std::string &hi){
  return regex_intersects_interval(re, lo, hi, std::regex::ECMAScript);
}

} // namespace qtl
