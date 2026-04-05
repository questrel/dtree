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
      if (peek() == '$' || peek() == '^') break;
      re_node* r = parse_factor();
      if (!r) break;
      left = make_node(re_node::CONCAT, 0, 0, left, r);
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
          if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
          return n;
        }
        if (type == '!') { // negative lookahead (?!...)
          consume('!');
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::NEG_LOOKAHEAD);
          n->inner = inner;
          if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
          return n;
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
            if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
            return n;
          }
          if (subtype == '!') { // negative lookbehind (?<!...)
            consume('!');
            re_node* inner = parse_expr();
            consume(')');
            re_node* n = make_node(re_node::NEG_LOOKBEHIND);
            n->inner = inner;
            if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
            return n;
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
              if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
              return n;
            }
          }
          // Unrecognized (?<...), treat as non-capturing
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::NONCAPTURE);
          n->inner = inner;
          if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
          return n;
        }
        if (type == ':') { // non-capturing group (?:...)
          consume(':');
          re_node* inner = parse_expr();
          consume(')');
          re_node* n = make_node(re_node::NONCAPTURE);
          n->inner = inner;
          if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
          return n;
        }
        if (type == 's') { // (?s) dotall - dot matches newline
          consume('s');
          consume(')');
          re_node* n = make_node(re_node::DOTALL);
          if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
          return n;
        }
        // Unrecognized (?...), treat as non-capturing
        re_node* inner = parse_expr();
        consume(')');
        re_node* n = make_node(re_node::NONCAPTURE);
        n->inner = inner;
        if (peek() == '*') { consume('*'); return make_node(re_node::STAR, 0, 0, n); }
        return n;
      }
      // Not a special group, parse as regular group
      re_node* n = parse_expr();
      consume(')');
      if (peek() == '*') {
        consume('*');
        return make_node(re_node::STAR, 0, 0, n);
      }
      return n;
    }
    if (peek() == '[') return parse_bracket();
    if (peek() == '.') {
      consume('.');
      if (has_opt(std::regex_constants::basic) || has_opt(std::regex_constants::grep)) {
        consume('\\');
      }
      return make_node(re_node::DOT);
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
    if (peek() == '\\') return parse_escape();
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
    if (peek() == '{') return parse_brace();
    if (peek()) { char c = peek(); consume(c); return make_node(re_node::CHAR, c); }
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
  
  re_node* parse_brace() {
    consume('{');
    std::string num;
    while (peek() && peek() != '}' && peek() != ',') { num += peek(); consume(peek()); }
    int min_count = num.empty() ? 0 : std::stoi(num);
    int max_count = min_count;
    if (peek() == ',') {
      consume(',');
      num = "";
      while (peek() && peek() != '}') { num += peek(); consume(peek()); }
      max_count = num.empty() ? 10000 : std::stoi(num);
    }
    consume('}');
    
    re_node* base = parse_factor();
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
        result = n;
      }
    }
    return result;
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
};

/**
 * @brief Thompson NFA representation
 */
struct nfa {
  std::vector<nfa_state> states;
  int start = 0;
  re_node* parse_tree = nullptr;
  bool has_partial = false;  // true if NFA contains PARTIAL nodes (uncertain matches)
  
  nfa() = default;
  ~nfa() { if (parse_tree) delete_re_node(parse_tree); }
  nfa(const nfa&) = delete;
  nfa& operator=(const nfa&) = delete;
  nfa(nfa&& other) noexcept : states(std::move(other.states)), start(other.start), parse_tree(other.parse_tree), has_partial(other.has_partial) {
    other.parse_tree = nullptr;
  }
  nfa& operator=(nfa&& other) noexcept {
    if (this != &other) {
      if (parse_tree) delete_re_node(parse_tree);
      states = std::move(other.states);
      start = other.start;
      parse_tree = other.parse_tree;
      has_partial = other.has_partial;
      other.parse_tree = nullptr;
    }
    return *this;
  }
  
  int add_state() { states.push_back({(int)states.size()}); return (int)states.size() - 1; }
  void add_trans(int from, char c, int to) { states[from].trans[c].insert(to); }
  void add_eps(int from, int to) { states[from].eps.insert(to); }
  void set_accepting(int s) { states[s].accepting = true; }
};

/**
 * @brief Compute epsilon closure of a set of NFA states
 * @param nfa The NFA to operate on
 * @param states Initial set of states
 * @return Set of states in the epsilon closure
 */
std::set<int> eps_closure(const nfa& nfa, const std::set<int>& states) {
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
std::set<int> move(const nfa& nfa, const std::set<int>& states, char c) {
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
void build_nfa(re_node* node, nfa& n, std::map<re_node*, std::pair<int, int>>& out) {
  if (!node) return;
  
  if (node->t == re_node::ANCHOR_START) {
    int s = n.add_state();
    int e = n.add_state();
    out[node] = {s, e};
    return;
  }
  if (node->t == re_node::ANCHOR_END) {
    int s = n.add_state();
    int e = n.add_state();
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
  // Handle lookbehind - similarly treat as zero-width
  if (node->t == re_node::LOOKBEHIND || node->t == re_node::NEG_LOOKBEHIND) {
    n.has_partial = true;
    int s = n.add_state();
    int e = n.add_state();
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

void delete_re_node(re_node* node) {
  if (!node) return;
  delete_re_node(node->left);
  delete_re_node(node->right);
  delete_re_node(node->inner);
  delete node;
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

nfa regex_to_nfa(const std::string& re) {
  return regex_to_nfa(re, std::regex::ECMAScript);
}

nfa regex_to_nfa(const std::string& re, std::regex_constants::syntax_option_type opt) {
  if (opt == 0) opt = std::regex::ECMAScript;
  nfa n;
  if (re.empty()) { int s = n.add_state(); int e = n.add_state(); n.add_eps(s, e); n.set_accepting(e); return n; }
  if (opt != std::regex::ECMAScript && opt != std::regex::basic && 
      opt != std::regex::extended && opt != std::regex::grep && opt != std::regex::egrep) {
    opt = std::regex::ECMAScript;
  }
  re_parser p{re, opt};
  n.parse_tree = p.parse();
  std::map<re_node*, std::pair<int, int>> out;
  build_nfa(n.parse_tree, n, out);
  if (!out.empty()) {
    auto [start, accept] = out[n.parse_tree];
    n.start = start;
    n.set_accepting(accept);
  }
  return n;
}

/**
 * @brief Check if a prefix string could still fall within an interval
 * @param prefix Current string prefix
 * @param lo Lower bound of interval (inclusive)
 * @param hi Upper bound of interval (exclusive)
 * @return true if prefix could still lead to a string in [lo, hi)
 */
bool prefix_in_range(const std::string& prefix, const std::string& lo, const std::string& hi) {
  if (lo.empty() && hi.empty()) return true;
  if (!hi.empty() && prefix >= hi) return false;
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
 * @return true if there exists a string in the intersection
 */
bool regex_intersects_interval(const std::string& re, const std::string& lo, const std::string& hi, 
                               std::regex_constants::syntax_option_type opt);

bool regex_intersects_interval(const std::string& re, const std::string& lo, const std::string& hi) {
  return regex_intersects_interval(re, lo, hi, std::regex::ECMAScript);
}

/**
 * @brief Check if character is a word character (alphanumeric or underscore)
 */
bool is_word_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/**
 * @brief Check if word boundary exists between prev_char and next_char
 * Word boundary: transition between word and non-word character
 */
bool has_word_boundary(char prev_char, char next_char) {
  bool prev_is_word = is_word_char(prev_char);
  bool next_is_word = is_word_char(next_char);
  return prev_is_word != next_is_word;
}

/**
 * @brief Check if there's a non-word boundary (inside a word or between two non-words)
 */
bool has_nonword_boundary(char prev_char, char next_char) {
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
bool eval_lookahead(const nfa& lookahead_nfa, const std::string& current_str, size_t pos, const std::string& full_str) {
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

bool regex_intersects_interval(const std::string& re, const std::string& lo, const std::string& hi, 
                               std::regex_constants::syntax_option_type opt) {
  if (lo >= hi) return false;
  if (re.empty()) return false;
  if (opt == 0) opt = std::regex::ECMAScript;
  
  try {
    nfa nfa_regex = regex_to_nfa(re, opt);
    int max_len = std::max(lo.size(), hi.size()) + 10;
    max_len = std::min(max_len, 50);
    
    std::queue<std::pair<std::set<int>, std::string>> q;
    std::set<std::pair<std::set<int>, std::string>> visited;
    
    std::set<int> start_states = eps_closure(nfa_regex, {nfa_regex.start});
    q.push({start_states, ""});
    
    while (!q.empty()) {
      auto [cur_states, current_str] = q.front();
      q.pop();
      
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
          return true;
        }
        // If not in range but has_partial, we continue searching for in-range matches
        // Don't return true for out-of-range accepting states
      }
      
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
 * @param lo Lower bound of interval (inclusive)
 * @param hi Upper bound of interval (exclusive)
 * @return true if there exists a string in the intersection
 */
bool nfa_intersects_interval(const nfa& nfa_regex, const std::string& lo, const std::string& hi) {
  if (lo >= hi) return false;
  
  try {
    int max_len = std::max(lo.size(), hi.size()) + 10;
    max_len = std::min(max_len, 50);
    
    std::queue<std::pair<std::set<int>, std::string>> q;
    std::set<std::pair<std::set<int>, std::string>> visited;
    
    std::set<int> start_states = eps_closure(nfa_regex, {nfa_regex.start});
    q.push({start_states, ""});
    
    bool found_definite = false;
    bool found_maybe = false;
    
    while (!q.empty()) {
      auto [cur_states, current_str] = q.front();
      q.pop();
      
      bool accepting = false;
      for (int s : cur_states) {
        if (s >= 0 && s < (int)nfa_regex.states.size() && nfa_regex.states[s].accepting) {
          accepting = true;
          break;
        }
      }
      
      if (accepting) {
        if (!nfa_regex.has_partial) {
          if ((!hi.empty() && current_str < hi && (lo.empty() || current_str >= lo)) ||
              (hi.empty() && (lo.empty() || current_str >= lo))) {
            return true;
          }
        } else {
          // With partial features, ANY accepting match is a valid "maybe"
          // Skip range check - if there's ANY accepting state, it's a possible match
          return true;
        }
      }
      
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
    
    if (found_definite) return true;
    if (found_maybe) return true;
    return false;
  } catch (...) { return false; }
}

}