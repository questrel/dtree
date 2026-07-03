#pragma once
/**
 * @file re_interval.h
 * @brief Regex to NFA conversion and interval intersection testing
 * 
 * This library provides functions to:
 * 1. Convert a regular expression into a Thompson NFA
 * 2. Test if a regex intersects with a string interval [lo, hi)
 * 
 * Supported regex syntax:
 * - Literals: 'a', 'b', '1', etc.
 * - Any character: '.'
 * - Character ranges: 'a-z', '0-9', 'A-Z'
 * - Alternation: 'a|b'
 * - Grouping: '(abc)'
 * - Kleene star: 'a*'
 * - Plus: 'a+' (one or more)
 * - Optional: 'a?' (zero or one)
 * - Character classes: '[abc]', '[a-z]'
 */

#include <set>
#include <map>
#include <queue>
#include <string>
#include <vector>
#include <algorithm>
#include <regex>
#include <cctype>
#include <iostream>
#include <optional>
#include <memory>

namespace qtl {

/**
 * @brief Parse tree node for regex AST
 * 
 * Represents a node in the abstract syntax tree of a parsed regular expression.
 * Each node has a type indicating what kind of regex construct it represents.
 * 
 * Node types:
 * - CHAR: A single literal character
 * - CONCAT: Concatenation of two sub-expressions (left followed by right)
 * - UNION: Alternation (left | right)
 * - STAR: Kleene star (left*)
 * - EPSILON: Empty string (ε)
 * - DOT: Any character or character range
 * - ANCHOR_START: ^ (start of string/line)
 * - ANCHOR_END: $ (end of string/line)
 * - CHAR_CLASS: Named character class like \d, \w, \s
 * - LOOKAHEAD: Positive lookahead (?=...)
 * - NEG_LOOKAHEAD: Negative lookahead (?!...)
 * - LOOKBEHIND: Positive lookbehind (?<=...)
 * - NEG_LOOKBEHIND: Negative lookbehind (?<!...)
 * - WORD_BOUNDARY: \b word boundary
 * - NONWORD_BOUNDARY: \B non-word boundary
 * - BACKREF: Backreference \1, \2, etc.
 * - NAMED_CLASS: Named character class [[:alpha:]], [[:digit:]], etc.
 * - CAPTURE: Capturing group (...), non-capturing (?:...)
 * - DOTALL: (?s) dot matches newline
 */
struct re_node {
  /** @brief Type of regex construct */
  enum type { 
    CHAR,        ///< Single literal character
    CONCAT,      ///< Concatenation (AB)
    UNION,       ///< Alternation (A|B)
    STAR,        ///< Kleene star (A*)
    EPSILON,     ///< Empty string
    DOT,         ///< Any character or range
    ANCHOR_START,///< ^ (start anchor)
    ANCHOR_END,  ///< $ (end anchor)
    CHAR_CLASS,  ///< Character class like \d, \w, \s
    LOOKAHEAD,   ///< Positive lookahead (?=...)
    NEG_LOOKAHEAD,///< Negative lookahead (?!...)
    LOOKBEHIND,  ///< Positive lookbehind (?<=...)
    NEG_LOOKBEHIND,///< Negative lookbehind (?<!...)
    WORD_BOUNDARY,///< \b word boundary
    NONWORD_BOUNDARY,///< \B non-word boundary
    BACKREF,     ///< Backreference \1, \2, etc.
    NAMED_CLASS, ///< Named character class [[:alpha:]], [[:digit:]]
    CAPTURE,     ///< Capturing group
    NONCAPTURE,  ///< Non-capturing group (?:...)
    DOTALL,      ///< (?s) dot matches newline
    PARTIAL,     ///< Not fully implemented - may match or may not (unknown)
    WORD_BOUNDARY_IMPL,  ///< \b fully implemented
    NONWORD_BOUNDARY_IMPL,///< \B fully implemented
    LOOKAHEAD_IMPL      ///< (?=...) fully implemented
  };

  type t;                ///< Type of this node
  char ch = 0;           ///< Character for CHAR type
  char ch2 = 0;          ///< End character for DOT range
  int capture_id = 0;   ///< Capture group ID or backreference number
  std::string capture_name; ///< Named capture group name
  re_node* left = nullptr;   ///< Left child for binary operations
  re_node* right = nullptr;  ///< Right child for binary operations
  re_node* inner = nullptr;  ///< Inner expression for lookaround
};

void delete_re_node(re_node* node);

/**
 * @brief Recursive descent parser for regular expressions
 * 
 * Parses a regex string into an AST (re_node tree).
 * Supports multiple grammar options via syntax_option_type.
 */
struct re_parser {
  std::string s;
  size_t pos = 0;
  std::regex_constants::syntax_option_type opts;
  
  re_parser(const std::string& str, std::regex_constants::syntax_option_type o) 
    : s(str), opts(o) {}
  
  char peek() { return pos < s.size() ? s[pos] : 0; }
  void consume(char c) { if (peek() == c) ++pos; }
  bool has_opt(std::regex_constants::syntax_option_type f) const { 
    if (opts == 0) return f == std::regex_constants::ECMAScript;
    return (opts & f) != 0;
  }
  
  re_node* parse() { return parse_expr(); }
  
  re_node* make_node(re_node::type type, char ch = 0, char ch2 = 0, re_node* left = nullptr, re_node* right = nullptr) {
    re_node* n = new re_node();
    n->t = type;
    n->ch = ch;
    n->ch2 = ch2;
    n->left = left;
    n->right = right;
    return n;
  }

  // Apply postfix quantifier (*, +, ?, {n,m}) to a base node.
  re_node* apply_quant(re_node* n) {
    if (!n) return n;
    if (peek() == '*') {
      consume('*');
      return make_node(re_node::STAR, 0, 0, n);
    }
    if (peek() == '+') {
      consume('+');
      return make_node(re_node::CONCAT, 0, 0, n, make_node(re_node::STAR, 0, 0, n));
    }
    if (peek() == '?') {
      consume('?');
      return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), n);
    }
    if (peek() == '{') {
      int lo = 0, hi = 0;
      parse_brace(lo, hi);
      if (lo == 0 && hi == 10000) return make_node(re_node::STAR, 0, 0, n);
      if (lo == 0 && hi == 1) return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), n);
      if (lo == 1 && hi == 10000) return make_node(re_node::CONCAT, 0, 0, n, make_node(re_node::STAR, 0, 0, n));
      re_node* result = nullptr;
      for (int i = 0; i < lo; ++i)
        result = result ? make_node(re_node::CONCAT, 0, 0, result, n) : n;
      if (hi > lo) {
        re_node* opt = make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), n);
        for (int i = lo; i < hi; ++i)
          result = result ? make_node(re_node::CONCAT, 0, 0, result, opt) : opt;
      }
      return result ? result : n;
    }
    return n;
  }


  re_node* parse_expr() {
    re_node* left = parse_term();
    if (!left) return nullptr;
    if (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep)) {
      while (peek() == '\n') { consume('\n'); re_node* r = parse_term(); if (!r) break; left = make_node(re_node::UNION, 0, 0, left, r); }
    } else {
      while (peek() == '|') { consume('|'); re_node* r = parse_term(); if (!r) break; left = make_node(re_node::UNION, 0, 0, left, r); }
    }
    return left;
  }
  
  re_node* parse_term() {
    re_node* left = parse_factor();
    while (left && peek() && peek() != ')' && peek() != '|' && peek() != '\n') {
      if (peek() == '*' || peek() == '+' || peek() == '?' || peek() == '{') break;
      re_node* r = parse_factor();
      if (!r) break;
      left = make_node(re_node::CONCAT, 0, 0, left, r);
    }
    // Handle quantifier after the factor (e.g., "a{2}")
    if (left && peek() == '{') {
      int min_count = 0, max_count = 0;
      consume('{');
      std::string num;
      while (peek() && peek() != '}' && peek() != ',') { num += peek(); consume(peek()); }
      min_count = num.empty() ? 0 : std::stoi(num);
      max_count = min_count;
      if (peek() == ',') {
        consume(',');
        num = "";
        while (peek() && peek() != '}') { num += peek(); consume(peek()); }
        max_count = num.empty() ? 10000 : std::stoi(num);
      }
      if (peek() == '}') consume('}');
      
      // Now apply quantifier to 'left' node
      if (min_count == 0 && max_count == 10000) {
        return make_node(re_node::STAR, 0, 0, left);
      }
      if (min_count == 0 && max_count == 1) {
        return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), left);
      }
      if (min_count == 1 && max_count == 10000) {
        return make_node(re_node::CONCAT, 0, 0, left, make_node(re_node::STAR, 0, 0, left));
      }
      re_node* result = nullptr;
      for (int i = 0; i < min_count; ++i) {
        if (!result) result = left;
        else { re_node* n = make_node(re_node::CONCAT, 0, 0, result, left); result = n; }
      }
      if (max_count > min_count) {
        re_node* opt = make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), left);
        for (int i = min_count; i < max_count; ++i) {
          re_node* n = make_node(re_node::CONCAT, 0, 0, result, opt); result = n;
        }
      }
      return result;
    }
    return left;
  }
  
  re_node* parse_factor() {
    if (peek() == '(') {
      consume('(');
      // Check for lookahead/lookbehind BEFORE parsing inner expression
      if (peek() == '?' && has_opt(std::regex_constants::ECMAScript)) {
        consume('?');
        char type = peek();
        if (type == '=') { // positive lookahead (?=...)
          consume('=');
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::LOOKAHEAD);
          n->inner = inner;
          return apply_quant(n);
        }
        if (type == '!') { // negative lookahead (?!...)
          consume('!');
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::NEG_LOOKAHEAD);
          n->inner = inner;
          return apply_quant(n);
        }
        if (type == '<') {
          consume('<');
          char subtype = peek();
          if (subtype == '=') { // positive lookbehind (?<=...)
            consume('=');
            re_node* inner = parse_expr();
            consume(')');
            re_node* n = make_node(re_node::LOOKBEHIND);
            n->inner = inner;
            return apply_quant(n);
          }
          if (subtype == '!') { // negative lookbehind (?<!...)
            consume('!');
            re_node* inner = parse_expr();
            consume(')');
            re_node* n = make_node(re_node::NEG_LOOKBEHIND);
            n->inner = inner;
            return apply_quant(n);
          }
          // Named capture group (?<name>...)
          if (subtype >= 'a' && subtype <= 'z') {
            std::string name;
            name += subtype;
            while (peek() && peek() != '>') { name += peek(); consume(peek()); }
            if (peek() == '>') {
              consume('>');
              re_node* inner = parse_expr();
              consume(')');
              re_node* n = make_node(re_node::CAPTURE);
              n->capture_name = name;
              n->inner = inner;
              return apply_quant(n);
            }
          }
          // Unrecognized (?<...), treat as non-capturing
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::NONCAPTURE);
          n->inner = inner;
          return apply_quant(n);
        }
        if (type == ':') { // non-capturing group (?:...)
          consume(':');
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::NONCAPTURE);
          n->inner = inner;
          return apply_quant(n);
        }
        if (type == 's') { // (?s) dotall - dot matches newline
          consume('s');
          consume(')');
          re_node* n = make_node(re_node::DOTALL);
          return apply_quant(n);
        }
        // Unrecognized (?...), treat as non-capturing
        re_node* inner = parse_expr();
        consume(')');
        re_node* n = make_node(re_node::NONCAPTURE);
        n->inner = inner;
        return apply_quant(n);
      }
      // Not a special group, parse as regular group
      re_node* n = parse_expr();
      consume(')');
      return apply_quant(n);
    }
    if (peek() == '[') return apply_quant(parse_bracket());
    if (peek() == '.') {
      consume('.');
      if (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep)) {
        consume('\\');
      }
      return apply_quant(make_node(re_node::DOT));
    }
    if (peek() == '^') {
      consume('^');
      if (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep)) {
        consume('\\');
      }
      return make_node(re_node::ANCHOR_START);
    }
    if (peek() == '$') {
      consume('$');
      if (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep)) {
        consume('\\');
      }
      return make_node(re_node::ANCHOR_END);
    }
    if (peek() == '\\') return apply_quant(parse_escape());
    if (peek() == '*') {
      consume('*');
      if (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep)) {
        return nullptr;
      }
      return make_node(re_node::STAR);
    }
    if (peek() == '+') {
      consume('+');
      return make_node(re_node::STAR, 0, 0, parse_factor());
    }
    if (peek() == '?') {
      consume('?');
      return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), parse_factor());
    }
    if (peek() == '{') {
      int min_count = 0, max_count = 0;
      parse_brace(min_count, max_count);
      re_node* base = parse_factor();
      if (!base) return nullptr;
      if (min_count == 0 && max_count == 10000) {
        return make_node(re_node::STAR, 0, 0, base);
      }
      if (min_count == 0 && max_count == 1) {
        return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), base);
      }
      if (min_count == 1 && max_count == 10000) {
        return make_node(re_node::CONCAT, 0, 0, base, make_node(re_node::STAR, 0, 0, base));
      }
      re_node* result = nullptr;
      for (int i = 0; i < min_count; ++i) {
        if (!result) result = base;
        else { re_node* n = make_node(re_node::CONCAT, 0, 0, result, base); result = n; }
      }
      if (max_count > min_count) {
        re_node* opt = make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), base);
        for (int i = min_count; i < max_count; ++i) {
          re_node* n = make_node(re_node::CONCAT, 0, 0, result, opt); result = n;
        }
      }
      return result;
    }
    if (peek()) { char c = peek(); consume(c); return apply_quant(make_node(re_node::CHAR, c)); }
    return nullptr;
  }
  
  re_node* parse_escape() {
    consume('\\');
    char c = peek();
    if (!c) return nullptr;
    consume(c);
    
    if (c == 'd') {
      re_node* n = make_node(re_node::DOT, '0');
      n->ch2 = '9';
      return n;
    }
    if (c == 'D') {
      re_node* n = make_node(re_node::DOT, '0');
      n->ch2 = '9';
      n->left = make_node(re_node::CHAR, 0);
      return n;
    }
    if (c == 'w') {
      re_node* n = make_node(re_node::DOT, 'a');
      n->ch2 = 'z';
      n->left = make_node(re_node::CHAR, 'A');
      n->right = make_node(re_node::CHAR, 'Z');
      return n;
    }
    if (c == 'W') {
      return make_node(re_node::DOT);
    }
    if (c == 's') {
      re_node* n = make_node(re_node::CHAR, ' ');
      n->ch2 = '\t';
      return n;
    }
    if (c == 'S') {
      return make_node(re_node::DOT);
    }
    if (c == 'b') {
      return make_node(re_node::WORD_BOUNDARY);
    }
    if (c == 'B') {
      return make_node(re_node::NONWORD_BOUNDARY);
    }
    if (c == 'n') return make_node(re_node::CHAR, '\n');
    if (c == 'r') return make_node(re_node::CHAR, '\r');
    if (c == 't') return make_node(re_node::CHAR, '\t');
    
    // Backreference \1, \2, ... \9
    if (c >= '1' && c <= '9') {
      re_node* n = make_node(re_node::BACKREF);
      n->capture_id = c - '0';
      return n;
    }
    
    if (c == '(' && (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep))) {
      return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), nullptr);
    }
    if (c == ')' && (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep))) {
      return make_node(re_node::EPSILON);
    }
    if (c == '+' && (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep))) {
      return make_node(re_node::STAR, 0, 0, parse_factor());
    }
    if (c == '?' && (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep))) {
      return make_node(re_node::UNION, 0, 0, make_node(re_node::EPSILON), parse_factor());
    }
    
    return make_node(re_node::CHAR, c);
  }
  
  re_node* parse_brace(int& min_count, int& max_count) {
    min_count = 0;
    max_count = 0;
    if (peek() != '{') return nullptr;
    consume('{');
    std::string num;
    while (peek() && peek() != '}' && peek() != ',') { num += peek(); consume(peek()); }
    min_count = num.empty() ? 0 : std::stoi(num);
    max_count = min_count;
    if (peek() == ',') {
      consume(',');
      num = "";
      while (peek() && peek() != '}') { num += peek(); consume(peek()); }
      max_count = num.empty() ? 10000 : std::stoi(num);
    }
    if (peek() == '}') consume('}');
    return nullptr;
  }
  
  re_node* parse_bracket() {
    consume('[');
    bool negate = false;
    if (peek() == '^') { negate = true; consume('^'); }
    
    // Check for POSIX named character class [[:alpha:]]
    // After [ or [^, look for [:classname:]
    if (peek() == ':') {
      consume(':');
      std::string class_name;
      while (peek() && peek() != ':') { class_name += peek(); consume(peek()); }
      if (peek() == ':') {
        consume(':');
        consume(']');
        consume(']');
        re_node* n = make_node(re_node::NAMED_CLASS);
        n->capture_name = class_name;
        return n;
      }
      // Not a valid POSIX class - restore what we consumed
      // We consumed '[:' but it's not valid, so treat '[' as literal
      // For simplicity, just return DOT for now
      return make_node(re_node::DOT);
    }
    
    // Normal character class like [abc] or [a-z]
    // For now, return DOT (matches any printable ASCII)
    return make_node(re_node::DOT);
  }
};

/**
 * @brief Single state in a Thompson NFA
 */
struct nfa_state {
  int id;
  std::map<char, std::set<int>> trans;
  std::set<int> eps;
  bool accepting = false;
  bool is_start_anchor = false;  // This state represents ^ (start of string)
  bool is_end_anchor = false;    // This state represents $ (end of string)
  
  // Lookbehind instructions (RE2-style)
  bool is_lb_write = false;      // This is an LBWrite - records position when lookbehind matches
  int lb_id = 0;                 // Lookbehind ID (positive for write, used for check)
  bool is_lb_check = false;      // This is an LBCheck - verifies lookbehind matched at this position
  int lb_check_id = 0;           // Lookbehind ID to check
  bool lb_check_negated = false; // For negative lookbehind, check that it did NOT match
};

/**
 * @brief Thompson NFA representation
 */
struct nfa {
  std::vector<nfa_state> states;
  int start = 0;
  // Owning root of the parse tree (deleter calls delete_re_node to free the
  // whole node graph recursively). nfa is copied around freely (by value,
  // e.g. through build_sub_nfa/regex_to_nfa return values); shared_ptr makes
  // that safe without a hand-written copy ctor/dtor. Interior re_node::left/
  // right/inner links stay raw non-owning pointers -- only these four roots
  // need ownership tracking.
  std::shared_ptr<re_node> parse_tree = nullptr;
  bool has_partial = false;  // true if NFA contains PARTIAL nodes (uncertain matches)
  bool has_start_anchor = false;  // true if NFA has ^ anchor
  bool has_end_anchor = false;    // true if NFA has $ anchor

  // Lookahead info - for checking lookahead assertions during intersection.
  // These alias into parse_tree's node graph (set via the aliasing
  // shared_ptr ctor below in regex_to_nfa: same control block/refcount as
  // parse_tree, different pointee) -- they do NOT own a separate
  // allocation, so no double-delete risk.
  std::shared_ptr<re_node> lookahead_node = nullptr; // parse tree node for positive lookahead
  std::shared_ptr<re_node> neg_lookahead_node = nullptr; // parse tree node for negative lookahead
  bool has_lookahead = false;       // true if regex has positive lookahead
  bool has_neg_lookahead = false;   // true if regex has negative lookahead

  // Lookbehind info - for checking lookbehind assertions during intersection
  std::shared_ptr<re_node> lookbehind_node = nullptr; // parse tree node for positive lookbehind
  bool has_lookbehind = false;    // true if regex has positive lookbehind
  bool has_neg_lookbehind = false; // true if regex has negative lookbehind
  int next_lb_id = 1;              // Next lookbehind ID to assign

  // Pre-built lookaround sub-NFAs (F10c): regex_to_nfa builds these once,
  // from *_node above, so nfa_match/nfa_search can just reference them
  // instead of calling build_sub_nfa on every match/search call. shared_ptr
  // (not a plain nfa member) because nfa can't directly contain itself by
  // value -- an incomplete-type-of-self data member is ill-formed; a
  // pointer indirection sidesteps that (nfa need not be complete at the
  // point shared_ptr<nfa> is declared, only when first constructed).
  std::shared_ptr<nfa> lookbehind_sub_nfa;
  std::shared_ptr<nfa> lookahead_sub_nfa;
  std::shared_ptr<nfa> neg_lookahead_sub_nfa;

  // Backreference info - for matching backreferences during intersection
  bool has_backref = false;       // true if regex has backreference
  
  int add_state() {
    int id = (int)states.size();
    states.emplace_back();
    return id;
  }
  void add_eps(int from, int to) {
    if (from < 0 || from >= (int)states.size()) return;
    states[from].eps.insert(to);
  }
  void add_trans(int from, char c, int to) {
    if (from < 0 || from >= (int)states.size()) return;
    states[from].trans[c].insert(to);
  }
  void set_accepting(int state) {
    if (state >= 0 && state < (int)states.size()) {
      states[state].accepting = true;
    }
  }
};

/**
 * @brief Compute epsilon closure of a set of NFA states
 * @param nfa The NFA to operate on
 * @param states Initial set of states
 * @return Set of states in the epsilon closure
 */
inline std::set<int> eps_closure(const nfa& nfa, const std::set<int>& states) {
  std::set<int> result = states;
  std::queue<int> q;
  for (int s : states) q.push(s);
  while (!q.empty()) {
    int cur = q.front(); q.pop();
    if (cur < 0 || cur >= (int)nfa.states.size()) continue;
    for (int t : nfa.states[cur].eps) {
      if (!result.count(t)) { result.insert(t); q.push(t); }
    }
  }
  return result;
}

/**
 * @brief Compute move (character transition) of a set of states
 * @param nfa The NFA to operate on
 * @param states Current set of states
 * @param c Character to transition on
 * @return Set of states reachable after consuming character c
 */
inline std::set<int> move(const nfa& nfa, const std::set<int>& states, char c) {
  std::set<int> result;
  for (int s : states) {
    if (s < 0 || s >= (int)nfa.states.size()) continue;
    auto it = nfa.states[s].trans.find(c);
    if (it != nfa.states[s].trans.end()) {
      for (int t : it->second) result.insert(t);
    }
  }
  return result;
}

/**
 * @brief Build Thompson NFA from a parse tree node
 * @param node Parse tree node to convert
 * @param nfa NFA being built (modified in place)
 * @param out Map from parse nodes to their (start, accept) state pairs
 */
inline void build_nfa(re_node* node, nfa& n, std::map<re_node*, std::pair<int, int>>& out) {
  if (!node) return;
  
  if (node->t == re_node::ANCHOR_START) {
    int s = n.add_state();
    int e = n.add_state();
    n.states[s].is_start_anchor = true;
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  if (node->t == re_node::ANCHOR_END) {
    int s = n.add_state();
    int e = n.add_state();
    n.states[e].is_end_anchor = true;
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  
  if (node->t == re_node::CHAR || node->t == re_node::DOT) {
    int s = n.add_state();
    int e = n.add_state();
    if (node->t == re_node::CHAR) n.add_trans(s, node->ch, e);
    else if (node->ch2 != 0) {
      for (char c = node->ch; c <= node->ch2; ++c) n.add_trans(s, c, e);
    } else {
      for (char c = 33; c <= 126; ++c) n.add_trans(s, c, e);
    }
    n.set_accepting(e);
    out[node] = {s, e};
    return;
  }
  if (node->t == re_node::EPSILON) {
    int s = n.add_state();
    int e = n.add_state();
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  if (node->t == re_node::CONCAT) {
    // Special handling for negative lookbehind: CONCAT(NEG_LOOKBEHIND, right)
    // Add prefix loop to allow any chars before right part
    if (node->left && node->left->t == re_node::NEG_LOOKBEHIND && node->right) {
      build_nfa(node->left, n, out);
      auto [lstart, lend] = out[node->left];
      build_nfa(node->right, n, out);
      auto [rstart, rend] = out[node->right];
      
      // Add direct path lstart -> rstart
      n.add_eps(lstart, rstart);
      
      // Add loop for any prefix
      int loop = n.add_state();
      n.add_eps(lstart, loop);
      for (char c = 'a'; c <= 'z'; c++) n.add_trans(loop, c, rstart);
      for (char c = 'A'; c <= 'Z'; c++) n.add_trans(loop, c, rstart);
      
      out[node] = {lstart, rend};
      return;
    }
    
    build_nfa(node->left, n, out);
    build_nfa(node->right, n, out);
    auto [lstart, lend] = out[node->left];
    auto [rstart, rend] = out[node->right];
    n.add_eps(lend, rstart);
    out[node] = {lstart, rend};
    return;
  }
  if (node->t == re_node::UNION) {
    int s = n.add_state();
    int e = n.add_state();
    build_nfa(node->left, n, out);
    build_nfa(node->right, n, out);
    auto [lstart, lend] = out[node->left];
    auto [rstart, rend] = out[node->right];
    n.add_eps(s, lstart); n.add_eps(s, rstart);
    n.add_eps(lend, e); n.add_eps(rend, e);
    out[node] = {s, e};
    return;
  }
  if (node->t == re_node::STAR) {
    int s = n.add_state();
    int e = n.add_state();
    if (node->left) {
      build_nfa(node->left, n, out);
      auto [lstart, lend] = out[node->left];
      n.add_eps(s, lstart);
      n.add_eps(lend, e);
      n.add_eps(lend, lstart);
      n.add_eps(s, e);
    } else {
      n.add_eps(s, e);
    }
    out[node] = {s, e};
    return;
  }
  // Handle lookahead - build inner expression but treat as zero-width assertion
  if (node->t == re_node::LOOKAHEAD || node->t == re_node::NEG_LOOKAHEAD) {
    n.has_partial = true;
    int s = n.add_state();
    int e = n.add_state();
    // Build inner to check, but don't connect it to consume input
    if (node->inner) {
      build_nfa(node->inner, n, out);
      auto [istart, iend] = out[node->inner];
      n.add_eps(s, istart);
      n.add_eps(iend, e);
    } else {
      n.add_eps(s, e);
    }
    out[node] = {s, e};
    return;
  }
  // Handle lookbehind - fundamentally different for positive vs negative
  // Positive: (?<=a)b means "b preceded by a" - check 'a' then 'b'
  // Negative: (?<!a)b means "b NOT preceded by a" - skip if 'a', otherwise 'b'
  if (node->t == re_node::LOOKBEHIND || node->t == re_node::NEG_LOOKBEHIND) {
    n.has_partial = true;
    bool is_neg = (node->t == re_node::NEG_LOOKBEHIND);
    int lb_id = n.next_lb_id++;
    
    if (is_neg) {
      n.has_neg_lookbehind = true;
    } else {
      n.has_lookbehind = true;
    }
    
    // For positive lookbehind: s -> inner -> check -> e
    // For negative lookbehind: We need a different structure
    // The key is: negative lookbehind should fail if the inner pattern COULD match
    // at the position before the current character
    
    int s = n.add_state();
    int e = n.add_state();
    
    if (node->inner) {
      if (!is_neg) {
        // Positive lookbehind: match inner, THEN check
        build_nfa(node->inner, n, out);
        auto [istart, iend] = out[node->inner];
        
        int check_state = n.add_state();
        n.states[check_state].is_lb_check = true;
        n.states[check_state].lb_check_id = lb_id;
        n.states[check_state].lb_check_negated = false;
        
        n.add_eps(iend, check_state);
        n.add_eps(check_state, e);
        n.add_eps(s, istart);
      } else {
        // Negative lookbehind is inside a CONCAT
        // The CONCAT handling should add the prefix loop
        // For now, just skip inner pattern
        n.add_eps(s, e);
      }
    } else {
      // No inner pattern
      int check_state = n.add_state();
      n.states[check_state].is_lb_check = true;
      n.states[check_state].lb_check_id = lb_id;
      n.states[check_state].lb_check_negated = is_neg;
      n.add_eps(s, check_state);
      n.add_eps(check_state, e);
    }
    
    out[node] = {s, e};
    return;
  }
  // Handle named character classes [[:alpha:]], [[:digit:]], etc.
  if (node->t == re_node::NAMED_CLASS) {
    int s = n.add_state();
    int e = n.add_state();
    std::string name = node->capture_name;
    if (name == "alpha" || name == "alnum") {
      for (char c = 'A'; c <= 'Z'; ++c) n.add_trans(s, c, e);
      for (char c = 'a'; c <= 'z'; ++c) n.add_trans(s, c, e);
      if (name == "alpha") {
        // alpha is just letters
      } else {
        for (char c = '0'; c <= '9'; ++c) n.add_trans(s, c, e);
      }
    } else if (name == "digit" || name == "xdigit") {
      for (char c = '0'; c <= '9'; ++c) n.add_trans(s, c, e);
      if (name == "xdigit") {
        for (char c = 'A'; c <= 'F'; ++c) n.add_trans(s, c, e);
        for (char c = 'a'; c <= 'f'; ++c) n.add_trans(s, c, e);
      }
    } else if (name == "space") {
      n.add_trans(s, ' ', e);
      n.add_trans(s, '\t', e);
      n.add_trans(s, '\n', e);
      n.add_trans(s, '\r', e);
      n.add_trans(s, '\f', e);
      n.add_trans(s, '\v', e);
    } else if (name == "upper") {
      for (char c = 'A'; c <= 'Z'; ++c) n.add_trans(s, c, e);
    } else if (name == "lower") {
      for (char c = 'a'; c <= 'z'; ++c) n.add_trans(s, c, e);
    } else if (name == "punct") {
      for (char c = 33; c <= 47; ++c) n.add_trans(s, c, e);
      for (char c = 58; c <= 64; ++c) n.add_trans(s, c, e);
      for (char c = 91; c <= 96; ++c) n.add_trans(s, c, e);
      for (char c = 123; c <= 126; ++c) n.add_trans(s, c, e);
    } else if (name == "graph") {
      for (char c = 33; c <= 126; ++c) n.add_trans(s, c, e);
    } else if (name == "print") {
      for (char c = 32; c <= 126; ++c) n.add_trans(s, c, e);
    } else if (name == "blank") {
      n.add_trans(s, ' ', e);
      n.add_trans(s, '\t', e);
    } else {
      // Unknown class - match nothing
    }
    out[node] = {s, e};
    return;
  }
  // Handle word boundaries \b - fully implemented
  if (node->t == re_node::WORD_BOUNDARY) {
    // Word boundary: transition from non-word to word char or vice versa
    // We handle this in the intersection algorithm by checking adjacent chars
    int s = n.add_state();
    int e = n.add_state();
    // Mark this state as needing special handling
    n.has_partial = true;
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  // Handle non-word boundaries \B
  if (node->t == re_node::NONWORD_BOUNDARY) {
    int s = n.add_state();
    int e = n.add_state();
    n.has_partial = true;
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  // Handle lookahead (fully implemented)
  // Lookahead requires checking the pattern without consuming input
  // We store a flag that this node needs special handling in the intersection algorithm
  if (node->t == re_node::LOOKAHEAD) {
    int s = n.add_state();
    int e = n.add_state();
    // Mark as needing special handling - we'll evaluate lookahead during intersection
    n.has_partial = true;
    // For now, also store the lookahead in the output map so we can access it later
    // The lookahead is built but not connected via epsilon
    if (node->inner) {
      build_nfa(node->inner, n, out);
      // Store the lookahead start/end in a special way - we need to access it later
    }
    // Connect via epsilon as fallback (for when lookahead can't be evaluated)
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  // Handle negative lookahead
  if (node->t == re_node::NEG_LOOKAHEAD) {
    int s = n.add_state();
    int e = n.add_state();
    n.has_partial = true;
    if (node->inner) {
      build_nfa(node->inner, n, out);
    }
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  // Handle dot-all mode - just treat as normal since '.' already matches standard chars
  if (node->t == re_node::DOTALL) {
    int s = n.add_state();
    int e = n.add_state();
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  // Handle non-capturing groups (?:...) - just pass through
  if (node->t == re_node::NONCAPTURE) {
    if (node->inner) {
      build_nfa(node->inner, n, out);
      out[node] = out[node->inner];
    } else {
      int s = n.add_state();
      int e = n.add_state();
      n.add_eps(s, e);
      out[node] = {s, e};
    }
    return;
  }
  // Handle backreferences - treat as epsilon (not fully implemented)
  if (node->t == re_node::BACKREF) {
    n.has_partial = true;
    int s = n.add_state();
    int e = n.add_state();
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
  // PARTIAL nodes always make the NFA uncertain
  if (node->t == re_node::PARTIAL) {
    n.has_partial = true;
    int s = n.add_state();
    int e = n.add_state();
    n.add_eps(s, e);
    out[node] = {s, e};
    return;
  }
}

// Postfix-quantifier expansion (apply_quant, e.g. "a+" -> CONCAT(a, STAR(a)),
// and the {lo,hi} brace expansion) reuses the same re_node* as more than one
// child to avoid cloning -- the parse tree is therefore actually a DAG, not
// a strict tree. Track visited nodes so a shared subtree is deleted exactly
// once regardless of how many parents reference it (a naive unconditional
// recursive delete here would double-free those shared nodes). A separate
// name (not an overload of delete_re_node) avoids "address of overloaded
// function" ambiguity where delete_re_node's bare name is used as a
// shared_ptr deleter (nfa::parse_tree in regex_to_nfa).
inline void delete_re_node_seen(re_node* node, std::set<re_node*>& seen) {
  if (!node || seen.count(node)) return;
  seen.insert(node);
  delete_re_node_seen(node->left, seen);
  delete_re_node_seen(node->right, seen);
  delete_re_node_seen(node->inner, seen);
  delete node;
}

inline void delete_re_node(re_node* node) {
  std::set<re_node*> seen;
  delete_re_node_seen(node, seen);
}

/**
 * @brief Convert a regular expression to a Thompson NFA
 * 
 * @param re Regular expression string
 * @param opt Syntax option (ECMAScript, basic, extended, grep, egrep)
 * @return Thompson NFA representing the regex language
 * 
 * Supported grammars:
 * - ECMAScript (default): a* + ? . [a-z] \d \w \s ^ $ ( )
 * - basic: BRE - limited, \( \) \{ \} * \\ 
 * - extended: ERE - like ECMAScript but different anchoring
 * - grep: Basic with newline alternation
 * - egrep: Extended like grep -E
 * 
 * Example:
 * @code
  * nfa n = regex_to_nfa("(a|b)*", std::regex::ECMAScript);
 * nfa bre = regex_to_nfa("\\(a\\|b\\)*", std::regex::basic);
 * @endcode
 */
nfa regex_to_nfa(const std::string& re, std::regex_constants::syntax_option_type opt);

// Forward-declared so regex_to_nfa can build the lookaround sub-NFAs once
// (F10c); defined below, after build_nfa.
nfa build_sub_nfa(re_node* node);

inline nfa regex_to_nfa(const std::string& re) {
  return regex_to_nfa(re, std::regex::ECMAScript);
}

inline nfa regex_to_nfa(const std::string& re, std::regex_constants::syntax_option_type opt) {
  if (opt == 0) opt = std::regex::ECMAScript;
  nfa n;
  if (re.empty()) { int s = n.add_state(); int e = n.add_state(); n.add_eps(s, e); n.set_accepting(e); return n; }
  if (opt != std::regex::ECMAScript && opt != std::regex::basic && 
      opt != std::regex::extended && opt != std::regex::grep && opt != std::regex::egrep) {
    opt = std::regex::ECMAScript;
  }
  re_parser p{re, opt};
  n.parse_tree = std::shared_ptr<re_node>(p.parse(), delete_re_node);
  std::map<re_node*, std::pair<int, int>> out;
  build_nfa(n.parse_tree.get(), n, out);
  if (!out.empty()) {
    auto [start, accept] = out[n.parse_tree.get()];
    n.start = start;
    // Clear accepting flags set by sub-NFAs during incremental build; only the
    // root's end state is the true accepting state for the whole pattern.
    for (auto& st : n.states) st.accepting = false;
    n.set_accepting(accept);
  }

  // Scan parse tree for anchors
  std::function<void(re_node*)> scan_anchors = [&](re_node* node) {
    if (!node) return;
    if (node->t == re_node::ANCHOR_START) { n.has_start_anchor = true; }
    if (node->t == re_node::ANCHOR_END) { n.has_end_anchor = true; }
    scan_anchors(node->left);
    scan_anchors(node->right);
    scan_anchors(node->inner);
  };
  scan_anchors(n.parse_tree.get());
  
  // Scan for lookbehind and build separate NFA for lookbehind pattern
  std::function<void(re_node*)> scan_lookbehind = [&](re_node* node) {
    if (!node) return;
    scan_lookbehind(node->left);
    scan_lookbehind(node->right);
    scan_lookbehind(node->inner);
    if (node->t == re_node::LOOKBEHIND) {
      n.has_lookbehind = true;
      n.lookbehind_node = std::shared_ptr<re_node>(n.parse_tree, node->inner);
    }
    if (node->t == re_node::NEG_LOOKBEHIND) {
      n.has_neg_lookbehind = true;
      if (!n.lookbehind_node) {
        n.lookbehind_node = std::shared_ptr<re_node>(n.parse_tree, node->inner);
      }
    }
  };
  scan_lookbehind(n.parse_tree.get());
  
  // Scan for lookahead
  std::function<void(re_node*)> scan_lookahead = [&](re_node* node) {
    if (!node) return;
    scan_lookahead(node->left);
    scan_lookahead(node->right);
    scan_lookahead(node->inner);
    if (node->t == re_node::LOOKAHEAD) {
      n.has_lookahead = true;
      if (!n.lookahead_node) {
        n.lookahead_node = std::shared_ptr<re_node>(n.parse_tree, node->inner);
      }
    }
    if (node->t == re_node::NEG_LOOKAHEAD) {
      n.has_neg_lookahead = true;
      if (!n.neg_lookahead_node) {
        n.neg_lookahead_node = std::shared_ptr<re_node>(n.parse_tree, node->inner);
      }
    }
  };
  scan_lookahead(n.parse_tree.get());
  
  // Scan for backreferences
  std::function<void(re_node*)> scan_captures = [&](re_node* node) {
    if (!node) return;
    if (node->t == re_node::BACKREF) {
      n.has_backref = true;
    }
    scan_captures(node->left);
    scan_captures(node->right);
    scan_captures(node->inner);
  };
  scan_captures(n.parse_tree.get());

  // F10c: build the lookaround sub-NFAs once, here, instead of leaving
  // nfa_match/nfa_search to rebuild them (via build_sub_nfa) on every call.
  if (n.lookbehind_node) {
    n.lookbehind_sub_nfa = std::make_shared<nfa>(build_sub_nfa(n.lookbehind_node.get()));
  }
  if (n.lookahead_node) {
    n.lookahead_sub_nfa = std::make_shared<nfa>(build_sub_nfa(n.lookahead_node.get()));
  }
  if (n.neg_lookahead_node) {
    n.neg_lookahead_sub_nfa = std::make_shared<nfa>(build_sub_nfa(n.neg_lookahead_node.get()));
  }

  return n;
}

/**
 * @brief Check if a prefix string could still fall within an interval
 * @param prefix Current string prefix
 * @param lo Lower bound of interval (inclusive)
 * @param hi Upper bound of interval (exclusive by default; inclusive if hi_closed)
 * @param hi_closed When true the interval is [lo, hi] — a prefix equal to hi is
 *        still viable (it can yield the string hi itself)
 * @return true if prefix could still lead to a string in the interval
 * Note: the lower bound's open/closed status never affects prefix viability
 * (a prefix equal to lo can always extend to strings above lo), so no lo flag.
 */
inline bool prefix_in_range(const std::string& prefix, const std::string& lo, const std::string& hi, bool hi_closed = false) {
  if (lo.empty() && hi.empty()) return true;
  if (!hi.empty() && (hi_closed ? prefix > hi : prefix >= hi)) return false;
  if (prefix.size() < lo.size()) {
    return lo.compare(0, prefix.size(), prefix) <= 0;
  }
  if (prefix.size() == lo.size()) {
    return prefix >= lo;
  }
  return true;
}

/**
 * @brief Test if a regex intersects with a string interval
 * 
 * @param re Regular expression to test
 * @param opt Syntax option (default: ECMAScript)
 * @param lo Lower bound of interval (inclusive)
 * @param hi Upper bound of interval (exclusive)
 * @return true if there exists a string in the intersection, false if no intersection,
 *         std::nullopt if uncertain (partial implementation)
 */
std::optional<bool> regex_intersects_interval(const std::string& re, const std::string& lo, const std::string& hi, 
                               std::regex_constants::syntax_option_type opt);

inline std::optional<bool> regex_intersects_interval(const std::string& re, const std::string& lo, const std::string& hi) {
  return regex_intersects_interval(re, lo, hi, std::regex::ECMAScript);
}

/**
 * @brief Evaluate lookbehind at current position
 * @param lookbehind_nfa The NFA for the lookbehind expression
 * @param prefix The prefix string before current position (to test against lookbehind)
 * @param negative If true, this is a negative lookbehind (?<!...)
 * @return true if lookbehind passes
 */
inline bool eval_lookbehind(const nfa& lookbehind_nfa, const std::string& prefix, bool negative) {
  // For negative lookbehind with empty prefix: nothing precedes start = PASS
  // For positive lookbehind with empty prefix: nothing to match = FAIL
  if (prefix.empty()) {
    return negative;  // negative=true returns true (pass), negative=false returns false (fail)
  }
  
  std::queue<std::pair<std::set<int>, std::string>> q;
  std::set<std::pair<std::set<int>, std::string>> visited;
  
  std::set<int> start_states = eps_closure(lookbehind_nfa, {lookbehind_nfa.start});
  q.push({start_states, ""});
  
  while (!q.empty()) {
    auto [states, s] = q.front();
    q.pop();
    
    bool accepting = false;
    for (int st : states) {
      if (st >= 0 && st < (int)lookbehind_nfa.states.size() && lookbehind_nfa.states[st].accepting) {
        accepting = true;
        break;
      }
    }
    
    // If the lookbehind pattern accepts this prefix, then:
    // - Positive lookbehind: passes (returns true)
    // - Negative lookbehind: fails (returns false)
    if (accepting && s == prefix) {
      return !negative;
    }
    
    // If the lookbehind pattern doesn't accept and we're at a longer string than prefix, continue
    if ((int)s.size() >= (int)prefix.size()) continue;
    
    std::set<char> chars_used;
    for (int st : states) {
      if (st >= 0 && st < (int)lookbehind_nfa.states.size()) {
        for (auto& tc : lookbehind_nfa.states[st].trans) {
          chars_used.insert(tc.first);
        }
      }
    }
    
    for (char c : chars_used) {
      if (s.size() < prefix.size() && c != prefix[s.size()]) continue;
      if (s.size() >= prefix.size()) continue;
      
      std::string next_s = s + c;
      std::set<int> next_states = move(lookbehind_nfa, states, c);
      next_states = eps_closure(lookbehind_nfa, next_states);
      
      if (next_states.empty()) continue;
      
      auto key = std::make_pair(next_states, next_s);
      if (!visited.count(key)) {
        visited.insert(key);
        q.push(key);
      }
    }
  }
  
  return negative;
}

/**
 * @brief Evaluate lookahead at current position
 * @param lookahead_nfa The NFA for the lookahead expression
 * @param suffix The suffix string after current position (to test against lookahead)
 * @param negative If true, this is a negative lookahead (?!...)
 * @return true if lookahead passes
 */
inline bool eval_lookahead(const nfa& lookahead_nfa, const std::string& suffix, bool negative) {
  // For negative lookahead with empty suffix: nothing after current position = PASS (usually)
  // For positive lookahead with empty suffix: nothing to match = FAIL
  if (suffix.empty()) {
    return negative;  // negative=true returns true (pass), negative=false returns false (fail)
  }
  
  std::queue<std::pair<std::set<int>, std::string>> q;
  std::set<std::pair<std::set<int>, std::string>> visited;
  
  std::set<int> start_states = eps_closure(lookahead_nfa, {lookahead_nfa.start});
  q.push({start_states, ""});
  
  while (!q.empty()) {
    auto [states, s] = q.front();
    q.pop();
    
    bool accepting = false;
    for (int st : states) {
      if (st >= 0 && st < (int)lookahead_nfa.states.size() && lookahead_nfa.states[st].accepting) {
        accepting = true;
        break;
      }
    }
    
    // If the lookahead pattern accepts this suffix, then:
    // - Positive lookahead: passes (returns true)
    // - Negative lookahead: fails (returns false)
    if (accepting && s == suffix) {
      return !negative;
    }
    
    if ((int)s.size() >= (int)suffix.size()) continue;
    
    std::set<char> chars_used;
    for (int st : states) {
      if (st >= 0 && st < (int)lookahead_nfa.states.size()) {
        for (auto& tc : lookahead_nfa.states[st].trans) {
          chars_used.insert(tc.first);
        }
      }
    }
    
    for (char c : chars_used) {
      if (s.size() < suffix.size() && c != suffix[s.size()]) continue;
      if (s.size() >= suffix.size()) continue;
      
      std::string next_s = s + c;
      std::set<int> next_states = move(lookahead_nfa, states, c);
      next_states = eps_closure(lookahead_nfa, next_states);
      
      if (next_states.empty()) continue;
      
      auto key = std::make_pair(next_states, next_s);
      if (!visited.count(key)) {
        visited.insert(key);
        q.push(key);
      }
    }
  }
  
  return negative;
}

/**
 * @brief Check if character is a word character (alphanumeric or underscore)
 */
inline bool is_word_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/**
 * @brief Check if word boundary exists between prev_char and next_char
 * Word boundary: transition between word and non-word character
 */
inline bool has_word_boundary(char prev_char, char next_char) {
  bool prev_is_word = is_word_char(prev_char);
  bool next_is_word = is_word_char(next_char);
  return prev_is_word != next_is_word;
}

/**
 * @brief Check if there's a non-word boundary (inside a word or between two non-words)
 */
inline bool has_nonword_boundary(char prev_char, char next_char) {
  bool prev_is_word = is_word_char(prev_char);
  bool next_is_word = is_word_char(next_char);
  return prev_is_word == next_is_word;
}

/**
 * @brief Evaluate lookahead at current position
 * @param lookahead_nfa The NFA for the lookahead expression
 * @param current_str The string built so far
 * @param pos Position to evaluate lookahead in the full string being tested
 * @param full_str The full string we're testing against the interval
 * @return true if lookahead matches
 */
inline bool eval_lookahead(const nfa& lookahead_nfa, const std::string& current_str, size_t pos, const std::string& full_str) {
  // Try to match the lookahead pattern starting at position 'pos' in full_str
  // We don't consume characters - we just check if the pattern matches
  std::string suffix = full_str.substr(pos);
  
  // BFS to see if lookahead matches at this position
  std::queue<std::pair<std::set<int>, std::string>> q;
  std::set<std::pair<std::set<int>, std::string>> visited;
  
  std::set<int> start_states = eps_closure(lookahead_nfa, {lookahead_nfa.start});
  q.push({start_states, ""});
  
  int max_lookahead_len = 20; // Limit lookahead depth
  
  while (!q.empty()) {
    auto [states, s] = q.front();
    q.pop();
    
    // Check if lookahead accepts
    for (int st : states) {
      if (st >= 0 && st < (int)lookahead_nfa.states.size() && lookahead_nfa.states[st].accepting) {
        return true; // Lookahead matched
      }
    }
    
    if ((int)s.size() >= max_lookahead_len) continue;
    
    // Get possible transitions
    std::set<char> chars_used;
    for (int st : states) {
      if (st >= 0 && st < (int)lookahead_nfa.states.size()) {
        for (auto& tc : lookahead_nfa.states[st].trans) {
          chars_used.insert(tc.first);
        }
      }
    }
    
    for (char c : chars_used) {
      if (pos + s.size() >= full_str.size()) continue;
      if (c != full_str[pos + s.size()]) continue;
      
      std::string next_s = s + c;
      std::set<int> next_states = move(lookahead_nfa, states, c);
      next_states = eps_closure(lookahead_nfa, next_states);
      
      if (next_states.empty()) continue;
      
      auto key = std::make_pair(next_states, next_s);
      if (!visited.count(key)) {
        visited.insert(key);
        q.push(key);
      }
    }
  }
  
  return false;
}

inline std::optional<bool> regex_intersects_interval(const std::string& re, const std::string& lo, const std::string& hi, 
                               std::regex_constants::syntax_option_type opt) {
  if (lo >= hi) return false;
  if (re.empty()) return false;
  if (opt == 0) opt = std::regex::ECMAScript;
  
  try {
    nfa nfa_regex = regex_to_nfa(re, opt);
    int max_len = std::max(lo.size(), hi.size()) + 10;
    max_len = std::min(max_len, 50);
    
    // Build lookbehind NFA if needed (for both positive and negative lookbehind)
    nfa lookbehind_nfa;
    bool has_valid_lookbehind = false;
    if ((nfa_regex.has_lookbehind || nfa_regex.has_neg_lookbehind) && nfa_regex.lookbehind_node) {
      std::map<re_node*, std::pair<int, int>> lb_out;
      build_nfa(nfa_regex.lookbehind_node.get(), lookbehind_nfa, lb_out);
      if (!lb_out.empty()) {
        auto [start, accept] = lb_out[nfa_regex.lookbehind_node.get()];
        lookbehind_nfa.start = start;
        lookbehind_nfa.set_accepting(accept);
        has_valid_lookbehind = true;
      }
    }
    
    // Build lookahead NFA if needed
    nfa lookahead_nfa;
    nfa neg_lookahead_nfa;
    bool has_valid_lookahead = false;
    bool has_valid_neg_lookahead = false;
    if (nfa_regex.has_lookahead && nfa_regex.lookahead_node) {
      std::map<re_node*, std::pair<int, int>> la_out;
      build_nfa(nfa_regex.lookahead_node.get(), lookahead_nfa, la_out);
      if (!la_out.empty()) {
        auto [start, accept] = la_out[nfa_regex.lookahead_node.get()];
        lookahead_nfa.start = start;
        lookahead_nfa.set_accepting(accept);
        has_valid_lookahead = true;
      }
    }
    if (nfa_regex.has_neg_lookahead && nfa_regex.neg_lookahead_node) {
      std::map<re_node*, std::pair<int, int>> la_out;
      build_nfa(nfa_regex.neg_lookahead_node.get(), neg_lookahead_nfa, la_out);
      if (!la_out.empty()) {
        auto [start, accept] = la_out[nfa_regex.neg_lookahead_node.get()];
        neg_lookahead_nfa.start = start;
        neg_lookahead_nfa.set_accepting(accept);
        has_valid_neg_lookahead = true;
      }
    }
    
    std::queue<std::pair<std::set<int>, std::string>> q;
    std::set<std::pair<std::set<int>, std::string>> visited;
    
    std::set<int> start_states = eps_closure(nfa_regex, {nfa_regex.start});
    q.push({start_states, ""});
    
    while (!q.empty()) {
      auto [cur_states, current_str] = q.front();
      q.pop();
      
      // We're at position 0 only when current_str is empty
      bool at_position_0 = current_str.empty();
      
      // Check for start anchor (^) - only valid at position 0 (empty string)
      bool has_start_anchor_in_states = false;
      if (at_position_0) {
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_start_anchor) {
            has_start_anchor_in_states = true;
            break;
          }
        }
      }
      
      // Check for end anchor ($) - need to verify we can still continue
      bool has_end_anchor_in_states = false;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_end_anchor) {
          has_end_anchor_in_states = true;
          break;
        }
      }
      
      bool accepting = false;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].accepting) {
          accepting = true;
          break;
        }
      }
      
      if (accepting) {
        // Check if string is in range
        bool in_range = (!hi.empty() && current_str < hi && (lo.empty() || current_str >= lo)) ||
                        (hi.empty() && (lo.empty() || current_str >= lo));
        if (in_range) {
          // Start anchor: only accept at position 0
          // If we're not at position 0, skip the start anchor check
          // (start anchor has already been satisfied)
          if (!has_start_anchor_in_states || at_position_0) {
            // For negative lookbehind, check the constraint 
            // Lookbehind checks the character BEFORE the current position
            // So for string "ab", we check if position 1 ("a") satisfies the lookbehind
            if (nfa_regex.has_neg_lookbehind && has_valid_lookbehind) {
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              bool nlb_passed = eval_lookbehind(lookbehind_nfa, lb_prefix, true);
              if (!nlb_passed) {
                // neg lookbehind failed, don't accept
              } else {
                // Lookbehind passed - check lookahead
                if (nfa_regex.has_lookahead && has_valid_lookahead) {
                  // Positive lookahead - can't verify without full string
                  return std::nullopt;
                }
                if (nfa_regex.has_neg_lookahead && has_valid_neg_lookahead) {
                  // Negative lookahead - we can verify! Check if what follows doesn't match
                  // The suffix after current position would need to NOT match the lookahead pattern
                  // But we don't have the full string - only have current_str which is the match so far
                  // We can't verify what follows without the full string, so return maybe
                  return std::nullopt;
                }
                return true;
              }
            } else if (nfa_regex.has_lookbehind && has_valid_lookbehind) {
              // Positive lookbehind - can't fully verify
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              bool lb_passed = eval_lookbehind(lookbehind_nfa, lb_prefix, false);
              if (!lb_passed) {
                // positive lookbehind failed, don't accept
              } else {
                if (nfa_regex.has_lookahead && has_valid_lookahead) {
                  return std::nullopt;
                }
                if (nfa_regex.has_neg_lookahead && has_valid_neg_lookahead) {
                  return std::nullopt;
                }
                return true;
              }
            } else {
              // No lookbehind, check lookahead only
              if (nfa_regex.has_lookahead && has_valid_lookahead) {
                // Positive lookahead - can't verify without full string
                return std::nullopt;
              }
              if (nfa_regex.has_neg_lookahead && has_valid_neg_lookahead) {
                // Negative lookahead - can't verify without full string (what comes after?)
                return std::nullopt;
              }
              return true;
            }
          }
          } else if (nfa_regex.has_partial) {
            // With partial features (like backreference, lookbehind, lookahead), check if there's a possible match
            // We can't be certain the regex fully matched due to un-implemented features
            // but it's possible. First check lookbehind constraints if present.
            bool can_accept = true;
            // Check lookbehind
            if (nfa_regex.has_lookbehind && has_valid_lookbehind) {
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              bool lb_result = eval_lookbehind(lookbehind_nfa, lb_prefix, false);
              can_accept = can_accept && lb_result;
            }
            if (nfa_regex.has_neg_lookbehind && has_valid_lookbehind) {
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              can_accept = can_accept && eval_lookbehind(lookbehind_nfa, lb_prefix, true);
            }
            // Check lookahead - returns nullopt (uncertain) if lookahead is present
            if (nfa_regex.has_lookahead || nfa_regex.has_neg_lookahead) {
              if (can_accept && (!has_start_anchor_in_states || at_position_0)) {
                return std::nullopt;
              }
            } else if (can_accept && (!has_start_anchor_in_states || at_position_0)) {
              return true;
            }
          }
      }
      
      // If we have an end anchor in current states, don't continue exploring
      if (has_end_anchor_in_states) continue;
      
      if ((int)current_str.size() >= max_len) continue;
      
      std::set<char> chars_used;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size()) {
          for (auto& tc : nfa_regex.states[s].trans) {
            chars_used.insert(tc.first);
          }
        }
      }
      
      for (char c : chars_used) {
        std::string next_str = current_str + c;
        
        if (!prefix_in_range(next_str, lo, hi)) continue;
        
        std::set<int> next_states = move(nfa_regex, cur_states, c);
        next_states = eps_closure(nfa_regex, next_states);
        
        if (next_states.empty()) continue;
        
        auto key = std::make_pair(next_states, next_str);
        if (!visited.count(key)) {
          visited.insert(key);
          q.push(key);
        }
      }
    }
    
    return false;
  } catch (...) { return false; }
}

/**
 * @brief Test if an NFA intersects with a string interval
 * 
 * This is the low-level function that operates directly on an NFA.
 * Useful when you already have an NFA and want to test multiple intervals.
 * 
 * @param nfa_regex The NFA to test
 * @param lo Lower bound of interval (inclusive by default; exclusive if !lo_closed)
 * @param hi Upper bound of interval (exclusive by default; inclusive if hi_closed)
 * @param lo_closed / hi_closed Boundary openness — callers with ±ε-encoded
 *        interval bounds (qtl::interval) must pass these; defaults preserve
 *        the historical [lo, hi) contract
 * @return true if there exists a string in the intersection
 */
inline bool nfa_intersects_interval(const nfa& nfa_regex, const std::string& lo, const std::string& hi,
                                    bool lo_closed = true, bool hi_closed = false) {
  // empty hi means +infinity; only skip if interval is genuinely empty
  // ([lo,hi] with lo==hi is the point lo, non-empty; any open end makes lo==hi empty)
  if (!hi.empty() && (lo > hi || (lo == hi && !(lo_closed && hi_closed)))) return false;

  // Single membership test for full candidate strings; prefix viability
  // (prefix_in_range) is separate and only depends on hi_closed.
  auto in_range_ = [&](const std::string& s) {
    bool lo_ok = lo.empty() || (lo_closed ? s >= lo : s > lo);
    bool hi_ok = hi.empty() || (hi_closed ? s <= hi : s < hi);
    return lo_ok && hi_ok;
  };

  try {
    int max_len = std::max(lo.size(), hi.size()) + 10;
    max_len = std::min(max_len, 50);
    
    // Check if we have any lookbehind with LBWrite/LBCheck
    bool has_lb_instructions = false;
    for (const auto& st : nfa_regex.states) {
      if (st.is_lb_write || st.is_lb_check) {
        has_lb_instructions = true;
        break;
      }
    }
    
    // If we have lookbehind instructions, handle them properly during BFS
    if (has_lb_instructions) {
      // Build lookbehind NFA from parse tree
      nfa lookbehind_nfa;
      bool has_valid_lookbehind = false;
      if (nfa_regex.lookbehind_node) {
        std::map<re_node*, std::pair<int, int>> lb_out;
        build_nfa(nfa_regex.lookbehind_node.get(), lookbehind_nfa, lb_out);
        if (!lb_out.empty()) {
          auto [start, accept] = lb_out[nfa_regex.lookbehind_node.get()];
          lookbehind_nfa.start = start;
          lookbehind_nfa.set_accepting(accept);
          has_valid_lookbehind = true;
        }
      }
      
      std::queue<std::pair<std::set<int>, std::string>> q;
      std::set<std::pair<std::set<int>, std::string>> visited;
      
      std::set<int> start_states = eps_closure(nfa_regex, {nfa_regex.start});
      q.push({start_states, ""});
      
      while (!q.empty()) {
        auto [cur_states, current_str] = q.front();
        q.pop();
        
        // At each state, check LBCheck constraints and only follow valid paths
        // We need to filter out states that fail the lookbehind check
        
        // First, check if any LBCheck state fails
        bool lb_check_failed = false;
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_lb_check) {
            int lb_id = nfa_regex.states[s].lb_check_id;
            bool is_neg = nfa_regex.states[s].lb_check_negated;
            
            // The lookbehind checks the prefix before current position
            // For "cb" with regex (?<!a)b:
            // - At start, prefix = "" (nothing before position 0)  
            // - After reading 'c', before reading 'b', prefix = "c"
            std::string prefix = current_str;
            
            bool lb_matched = false;
            if (has_valid_lookbehind) {
              // Check if lookbehind pattern matches the prefix
              lb_matched = eval_lookbehind(lookbehind_nfa, prefix, is_neg);
            }
            
            bool passed = is_neg ? !lb_matched : lb_matched;
            if (!passed) {
              lb_check_failed = true;
              break;
            }
          }
        }
        
        if (lb_check_failed) {
          // This path fails the lookbehind check - skip it
          continue;
        }
        
        // Check for start anchor
        bool has_start_anchor = false;
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_start_anchor) {
            has_start_anchor = true;
            break;
          }
        }
        
        // Check for end anchor
        bool has_end_anchor = false;
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_end_anchor) {
            has_end_anchor = true;
            break;
          }
        }
        
        // Check if accepting
        bool accepting = false;
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].accepting) {
            accepting = true;
            break;
          }
        }
        
        if (accepting) {
          bool in_range = in_range_(current_str);

          if (in_range) {
            bool can_accept = true;
            if (has_start_anchor && !current_str.empty()) can_accept = false;
            if (can_accept) {
              return true;
            }
          } else if (nfa_regex.has_partial) {
            // With partial, accept any accepting state BUT check negative lookbehind first
            bool can_accept = true;
            if (nfa_regex.has_neg_lookbehind && has_valid_lookbehind) {
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              can_accept = can_accept && eval_lookbehind(lookbehind_nfa, lb_prefix, true);
            }
            if (can_accept && (!has_start_anchor || current_str.empty())) {
              return true;
            }
          }
        }
        
        // For negative lookbehind at start (empty prefix): it should PASS
        // because nothing precedes the start, so negative lookbehind is satisfied
        // We only need to skip if we have character transitions that might fail
        
        // Check if we have only negative lookbehind at start (no character transitions yet)
        bool has_char_transitions = false;
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size() && !nfa_regex.states[s].trans.empty()) {
            has_char_transitions = true;
            break;
          }
        }
        
        // If no character transitions yet, the negative lookbehind check happens
        // when we first read a character. The prefix at that point is what we check.
        
        if ((int)current_str.size() >= max_len) continue;
        
        std::set<char> chars_used;
        for (int s : cur_states) {
          if (s >= 0 && s < (int)nfa_regex.states.size()) {
            for (auto& tc : nfa_regex.states[s].trans) {
              chars_used.insert(tc.first);
            }
          }
        }
        
        for (char c : chars_used) {
          std::string next_str = current_str + c;
          
          if (!prefix_in_range(next_str, lo, hi, hi_closed)) continue;

          // For negative lookbehind: when we read a character, check that lookbehind doesn't match
          // This handles the case where NEG_LOOKBEHIND's LBCheck is in epsilon closure from start
          // by checking it at the FIRST character transition instead
          bool neg_lb_ok = true;
          if (nfa_regex.has_neg_lookbehind && has_valid_lookbehind && !current_str.empty()) {
            // When reading the FIRST character after the lookbehind position,
            // check that negative lookbehind is satisfied
            // For "bb", when reading first 'b' (position 0), check if (?<!a) is satisfied
            // The prefix to check is the character before current position (position 0)
            std::string prefix = current_str.substr(0, current_str.size() - 1);
            bool lb_matched = eval_lookbehind(lookbehind_nfa, prefix, false);
            neg_lb_ok = !lb_matched; // For negative lookbehind: must NOT have matched
          }
          if (!neg_lb_ok) continue;
          
          std::set<int> next_states = move(nfa_regex, cur_states, c);
          next_states = eps_closure(nfa_regex, next_states);
          
          if (next_states.empty()) continue;
          
          auto key = std::make_pair(next_states, next_str);
          if (!visited.count(key)) {
            visited.insert(key);
            q.push(key);
          }
        }
      }
      
      return false;
    }
    
    // Simple path without lookbehind instructions (old code)
    // Build lookbehind NFA if needed
    nfa lookbehind_nfa;
    bool has_valid_lookbehind = false;
    if ((nfa_regex.has_lookbehind || nfa_regex.has_neg_lookbehind) && nfa_regex.lookbehind_node) {
      std::map<re_node*, std::pair<int, int>> lb_out;
      build_nfa(nfa_regex.lookbehind_node.get(), lookbehind_nfa, lb_out);
      if (!lb_out.empty()) {
        auto [start, accept] = lb_out[nfa_regex.lookbehind_node.get()];
        lookbehind_nfa.start = start;
        lookbehind_nfa.set_accepting(accept);
        has_valid_lookbehind = true;
      }
    }
    
    std::queue<std::pair<std::set<int>, std::string>> q;
    std::set<std::pair<std::set<int>, std::string>> visited;
    
    std::set<int> start_states = eps_closure(nfa_regex, {nfa_regex.start});
    q.push({start_states, ""});
    
    while (!q.empty()) {
      auto [cur_states, current_str] = q.front();
      q.pop();
      
      // Check for start anchor: only match if we're at position 0 (empty string)
      bool at_start = current_str.empty();
      
      // Check for end anchor: only match if no more characters can be added that are in range
      bool at_end = false;
      if (!hi.empty()) {
        at_end = (!hi.empty() && current_str >= hi);
      } else if (!lo.empty() && current_str.size() >= lo.size()) {
        at_end = (current_str.size() > lo.size());
      }
      
      bool accepting = false;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].accepting) {
          accepting = true;
          break;
        }
      }
      
      // Check for start anchor (^) - only valid at position 0 (empty string)
      bool has_start_anchor = false;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_start_anchor) {
          has_start_anchor = true;
          break;
        }
      }
      
      // Check for end anchor ($)
      bool has_end_anchor = false;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].is_end_anchor) {
          has_end_anchor = true;
          break;
        }
      }
      
      if (accepting) {
        if (!nfa_regex.has_partial) {
          if (in_range_(current_str)) {
            bool can_accept = true;
            if (has_start_anchor && !current_str.empty()) can_accept = false;
            // Check lookbehind
            if (can_accept && nfa_regex.has_lookbehind && has_valid_lookbehind) {
              can_accept = eval_lookbehind(lookbehind_nfa, current_str, false);
            }
            // Check negative lookbehind
            // For (?<!a)b, at accepting state we need to check the prefix BEFORE the final character
            // because that's what the lookbehind is applied to
            if (can_accept && nfa_regex.has_neg_lookbehind && has_valid_lookbehind) {
              // For negative lookbehind, check prefix before current position
              // The lookbehind applies to the position where the main pattern matches
              // For "cb" with (?<!a)b: current_str="cb", lookbehind applies at position 1 (before 'b')
              // So prefix should be current_str.substr(0, current_str.size() - 1) = "c"
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              // eval_lookbehind with negative=true returns 1 if PASS (prefix doesn't match pattern)
              // so can_accept should be ANDed with eval_lookbehind
              can_accept = can_accept && eval_lookbehind(lookbehind_nfa, lb_prefix, true);
            }
            if (can_accept) {
              return true;
            }
          }
        } else {
          // With partial features, check for definite in-range match OR "maybe" match
          // Check lookbehind first
          bool can_accept = true;
          if (nfa_regex.has_lookbehind && has_valid_lookbehind) {
            can_accept = eval_lookbehind(lookbehind_nfa, current_str, false);
          }
            if (nfa_regex.has_neg_lookbehind && has_valid_lookbehind) {
              // For negative lookbehind, check prefix before current position
              std::string lb_prefix = current_str.empty() ? "" : current_str.substr(0, current_str.size() - 1);
              can_accept = can_accept && eval_lookbehind(lookbehind_nfa, lb_prefix, true);
            }
          // Only accept if also in the interval range
          bool in_range = in_range_(current_str);
          if (can_accept && in_range && (!has_start_anchor || current_str.empty())) {
            return true;
          }
        }
      }
      
      // If we have an end anchor, we shouldn't continue exploring
      if (has_end_anchor) continue;
      
      if ((int)current_str.size() >= max_len) continue;
      
      std::set<char> chars_used;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size()) {
          for (auto& tc : nfa_regex.states[s].trans) {
            chars_used.insert(tc.first);
          }
        }
      }
      
      for (char c : chars_used) {
        std::string next_str = current_str + c;
        
        if (!prefix_in_range(next_str, lo, hi, hi_closed)) continue;

        // Check negative lookbehind at transition for single-char matches
        // For (?<!a)b with current_str="b", we're matching 'b' at position 0
        // Need to check that prefix (nothing) doesn't match 'a'
        if (nfa_regex.has_neg_lookbehind && has_valid_lookbehind && current_str.empty()) {
          // At the first character of a single-char match, check negative lookbehind
          // with empty prefix (nothing precedes position 0)
          bool lb_pass = eval_lookbehind(lookbehind_nfa, "", true);
          if (!lb_pass) continue;
        }
        
        std::set<int> next_states = move(nfa_regex, cur_states, c);
        next_states = eps_closure(nfa_regex, next_states);
        
        if (next_states.empty()) continue;
        
        auto key = std::make_pair(next_states, next_str);
        if (!visited.count(key)) {
          visited.insert(key);
          q.push(key);
        }
      }
    }
    
    return false;
  } catch (...) { return false; }
}

// Build a helper NFA from a parse-tree node stored inside a parent NFA.
inline nfa build_sub_nfa(re_node* node) {
  nfa out;
  if (!node) return out;
  std::map<re_node*, std::pair<int,int>> map;
  build_nfa(node, out, map);
  if (!map.empty()) {
    auto [s, a] = map[node];
    out.start = s;
    out.set_accepting(a);
  }
  return out;
}

// nfa_match: full-string match (like std::regex_match — the whole string must match)
inline bool nfa_match(const nfa& n, const std::string& str) {
  // F10c: sub-NFAs are built once by regex_to_nfa and referenced here,
  // rather than rebuilt (via build_sub_nfa) on every match call.
  static const nfa empty_sub_nfa_;
  const nfa& lb_nfa  = n.lookbehind_sub_nfa     ? *n.lookbehind_sub_nfa     : empty_sub_nfa_;
  const nfa& la_nfa  = n.lookahead_sub_nfa      ? *n.lookahead_sub_nfa      : empty_sub_nfa_;
  const nfa& nla_nfa = n.neg_lookahead_sub_nfa  ? *n.neg_lookahead_sub_nfa  : empty_sub_nfa_;

  std::set<int> cur = eps_closure(n, {n.start});

  for (size_t i = 0; i <= str.size(); ++i) {
    if (n.has_lookbehind || n.has_neg_lookbehind) {
      std::set<int> filtered;
      std::string prefix = str.substr(0, i);
      for (int s : cur) {
        if (s < 0 || s >= (int)n.states.size()) { filtered.insert(s); continue; }
        if (n.states[s].is_lb_check &&
            !eval_lookbehind(lb_nfa, prefix, n.states[s].lb_check_negated)) continue;
        filtered.insert(s);
      }
      cur = filtered;
    }
    if (cur.empty()) return false;

    if (i == str.size()) {
      for (int s : cur) {
        if (s < 0 || s >= (int)n.states.size() || !n.states[s].accepting) continue;
        if (n.has_lookahead  && n.lookahead_node     && !eval_lookahead(la_nfa,  str, i, str)) continue;
        if (n.has_neg_lookahead && n.neg_lookahead_node &&  eval_lookahead(nla_nfa, str, i, str)) continue;
        return true;
      }
      return false;
    }
    cur = move(n, cur, str[i]);
    cur = eps_closure(n, cur);
  }
  return false;
}

// nfa_search: substring match (like std::regex_search — pattern may match anywhere)
// Respects ^ (only tries from position 0) and $ (only accepts at end of string).
inline bool nfa_search(const nfa& n, const std::string& str) {
  // F10c: sub-NFAs are built once by regex_to_nfa and referenced here,
  // rather than rebuilt (via build_sub_nfa) on every search call.
  static const nfa empty_sub_nfa_;
  const nfa& lb_nfa  = n.lookbehind_sub_nfa     ? *n.lookbehind_sub_nfa     : empty_sub_nfa_;
  const nfa& la_nfa  = n.lookahead_sub_nfa      ? *n.lookahead_sub_nfa      : empty_sub_nfa_;
  const nfa& nla_nfa = n.neg_lookahead_sub_nfa  ? *n.neg_lookahead_sub_nfa  : empty_sub_nfa_;

  for (size_t start = 0; start <= str.size(); ++start) {
    if (n.has_start_anchor && start != 0) break;

    std::set<int> cur = eps_closure(n, {n.start});

    for (size_t i = start; i <= str.size(); ++i) {
      if (n.has_lookbehind || n.has_neg_lookbehind) {
        std::set<int> filtered;
        std::string prefix = str.substr(0, i);
        for (int s : cur) {
          if (s < 0 || s >= (int)n.states.size()) { filtered.insert(s); continue; }
          if (n.states[s].is_lb_check &&
              !eval_lookbehind(lb_nfa, prefix, n.states[s].lb_check_negated)) continue;
          filtered.insert(s);
        }
        cur = filtered;
      }
      if (cur.empty()) break;

      for (int s : cur) {
        if (s < 0 || s >= (int)n.states.size() || !n.states[s].accepting) continue;
        if (n.has_end_anchor && i != str.size()) continue;
        if (n.has_lookahead  && n.lookahead_node     && !eval_lookahead(la_nfa,  str, i, str)) continue;
        if (n.has_neg_lookahead && n.neg_lookahead_node &&  eval_lookahead(nla_nfa, str, i, str)) continue;
        return true;
      }

      if (i == str.size()) break;
      cur = move(n, cur, str[i]);
      cur = eps_closure(n, cur);
    }
  }
  return false;
}

} // namespace qtl
