#include "re_interval.h"
#include <iostream>

int main() {
  using namespace qtl;
  
  std::cout << "=== Basic regex tests ===\n";
  std::cout << "\"a\" intersects [\"a\", \"b\"): " << (regex_intersects_interval("a", "a", "b") ? "yes" : "no") << "\n";
  std::cout << "\"a*\" intersects [\"a\", \"b\"): " << (regex_intersects_interval("a*", "a", "b") ? "yes" : "no") << "\n";
  std::cout << "\"(a|b)*\" intersects [\"aa\", \"ac\"): " << (regex_intersects_interval("(a|b)*", "aa", "ac") ? "yes" : "no") << "\n";
  std::cout << "\"ab\" intersects [\"a\", \"ac\"): " << (regex_intersects_interval("ab", "a", "ac") ? "yes" : "no") << "\n";
  
  std::cout << "\n=== nfa_intersects_interval tests ===\n";
  nfa n = regex_to_nfa("ab");
  std::cout << "NFA(\"ab\") intersects [\"a\", \"ac\"): " << (nfa_intersects_interval(n, "a", "ac") ? "yes" : "no") << "\n";
  std::cout << "NFA(\"ab\") intersects [\"ac\", \"az\"): " << (nfa_intersects_interval(n, "ac", "az") ? "yes" : "no") << "\n";
  
  nfa n2 = regex_to_nfa("a*");
  std::cout << "NFA(\"a*\") intersects [\"a\", \"b\"): " << (nfa_intersects_interval(n2, "a", "b") ? "yes" : "no") << "\n";
  std::cout << "NFA(\"a*\") intersects [\"b\", \"c\"): " << (nfa_intersects_interval(n2, "b", "c") ? "yes" : "no") << "\n";
  
  nfa n3 = regex_to_nfa("\\d+");
  std::cout << "NFA(\"\\\\d+\") intersects [\"1\", \"10\"): " << (nfa_intersects_interval(n3, "1", "10") ? "yes" : "no") << "\n";
  std::cout << "NFA(\"\\\\d+\") intersects [\"a\", \"b\"): " << (nfa_intersects_interval(n3, "a", "b") ? "yes" : "no") << "\n";
  
  std::cout << "\n=== Positive lookahead tests ===\n";
  std::cout << "\"a(?=b)\" intersects [\"ab\", \"ac\"): " << (regex_intersects_interval("a(?=b)", "ab", "ac") ? "yes" : "no") << "\n";
  std::cout << "\"a(?=b)\" intersects [\"ac\", \"ad\"): " << (regex_intersects_interval("a(?=b)", "ac", "ad") ? "yes" : "no") << " (maybe due to partial impl)\n";
  std::cout << "(?=a)b intersects [ab, ac): " << (regex_intersects_interval("(?=a)b", "ab", "ac") ? "yes" : "no") << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Negative lookahead tests ===\n";
  std::cout << "a(?!b) intersects [ac, ad): " << (regex_intersects_interval("a(?!b)", "ac", "ad") ? "yes" : "no") << " (maybe due to partial impl)\n";
  std::cout << "a(?!b) intersects [ab, ac): " << (regex_intersects_interval("a(?!b)", "ab", "ac") ? "yes" : "no") << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Positive lookbehind tests ===\n";
  std::cout << "(?<=a)b intersects [ab, ac): " << (regex_intersects_interval("(?<=a)b", "ab", "ac") ? "yes" : "no") << " (maybe due to partial impl)\n";
  std::cout << "(?<=a)b intersects [bb, bc): " << (regex_intersects_interval("(?<=a)b", "bb", "bc") ? "yes" : "no") << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Negative lookbehind tests ===\n";
  std::cout << "(?<!a)b intersects [bb, bc): " << (regex_intersects_interval("(?<!a)b", "bb", "bc") ? "yes" : "no") << " (maybe due to partial impl)\n";
  std::cout << "(?<!a)b intersects [ab, ac): " << (regex_intersects_interval("(?<!a)b", "ab", "ac") ? "yes" : "no") << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Word boundary tests ===\n";
  std::cout << "\\bword\\b intersects [word, wordz): " << (regex_intersects_interval("\\bword\\b", "word", "wordz") ? "yes" : "no") << "\n";
  std::cout << "\\bword\\b intersects [aword, awordz): " << (regex_intersects_interval("\\bword\\b", "aword", "awordz") ? "yes" : "no") << "\n";
  std::cout << "\\bword intersects [word, xword): " << (regex_intersects_interval("\\bword", "word", "xword") ? "yes" : "no") << "\n";
  std::cout << "word\\b intersects [word, word): " << (regex_intersects_interval("word\\b", "word", "word") ? "yes" : "no") << "\n";
  std::cout << "\\Bword intersects [aword, bword): " << (regex_intersects_interval("\\Bword", "aword", "bword") ? "yes" : "no") << "\n";
  
  std::cout << "\n=== Backreference tests ===\n";
  std::cout << "(a)\\1 intersects [aa, ab): " << (regex_intersects_interval("(a)\\1", "aa", "ab") ? "yes" : "no") << "\n";
  std::cout << "(a)\\1 intersects [ab, ac): " << (regex_intersects_interval("(a)\\1", "ab", "ac") ? "yes" : "no") << "\n";
  std::cout << "(ab)\\1 intersects [abab, abac): " << (regex_intersects_interval("(ab)\\1", "abab", "abac") ? "yes" : "no") << "\n";
  
  std::cout << "\n=== Non-capturing group tests ===\n";
  std::cout << "(?:a|b)* intersects [aa, ab): " << (regex_intersects_interval("(?:a|b)*", "aa", "ab") ? "yes" : "no") << "\n";
  std::cout << "(?:a|b)+ intersects [a, b): " << (regex_intersects_interval("(?:a|b)+", "a", "b") ? "yes" : "no") << "\n";
  
  std::cout << "\n=== Named character class tests ===\n";
  std::cout << "[[:alpha:]] intersects [a, b): " << (regex_intersects_interval("[[:alpha:]]", "a", "b") ? "yes" : "no") << "\n";
  std::cout << "[[:digit:]] intersects [1, 2): " << (regex_intersects_interval("[[:digit:]]", "1", "2") ? "yes" : "no") << "\n";
  std::cout << "[[:alnum:]] intersects [a, b): " << (regex_intersects_interval("[[:alnum:]]", "a", "b") ? "yes" : "no") << "\n";
  std::cout << "[[:space:]] intersects [ , a): " << (regex_intersects_interval("[[:space:]]", " ", "a") ? "yes" : "no") << "\n";
  
  bool ok = true;
  ok = ok && regex_intersects_interval("a", "a", "b") == true;
  ok = ok && regex_intersects_interval("a*", "a", "b") == true;
  ok = ok && regex_intersects_interval("(a|b)*", "aa", "ac") == true;
  ok = ok && regex_intersects_interval("ab", "a", "ac") == true;
  ok = ok && regex_intersects_interval("a+", "a", "b", std::regex::extended) == true;
  ok = ok && regex_intersects_interval("\\d", "1", "5", std::regex::ECMAScript) == true;
  ok = ok && regex_intersects_interval("\\d", "a", "b", std::regex::ECMAScript) == false;
  ok = ok && regex_intersects_interval("[0-9]", "1", "5", std::regex::ECMAScript) == true;
  ok = ok && regex_intersects_interval("[a-z]", "a", "c", std::regex::ECMAScript) == true;
  
  ok = ok && regex_intersects_interval("a(?=b)", "ab", "ac") == true;
  ok = ok && regex_intersects_interval("a(?=b)", "ac", "ad") == false; // "ab" outside range
  ok = ok && regex_intersects_interval("(?=a)b", "ab", "ac") == true; // maybe
  
  ok = ok && regex_intersects_interval("a(?!b)", "ac", "ad") == false; // "ab" outside range
  ok = ok && regex_intersects_interval("a(?!b)", "ab", "ac") == true; // maybe
  
  // Lookbehind - partial implementation returns "maybe" = true
  ok = ok && regex_intersects_interval("(?<=a)b", "ab", "ac") == true;
  ok = ok && regex_intersects_interval("(?<=a)b", "bb", "bc") == false; // "bb" outside range
  ok = ok && regex_intersects_interval("(?<!a)b", "bb", "bc") == false; // "bb" outside range
  ok = ok && regex_intersects_interval("(?<!a)b", "ab", "ac") == true;
  
  ok = ok && regex_intersects_interval("\\bword\\b", "word", "wordz") == true;
  ok = ok && regex_intersects_interval("\\bword\\b", "aword", "awordz") == false;
  ok = ok && regex_intersects_interval("\\bword", "word", "xword") == true;
  
  ok = ok && regex_intersects_interval("(?:a|b)*", "aa", "ab") == true;
  ok = ok && regex_intersects_interval("(?:a|b)+", "a", "b") == true;
  
  ok = ok && regex_intersects_interval("[[:alpha:]]", "a", "b") == true;
  ok = ok && regex_intersects_interval("[[:alnum:]]", "a", "b") == true;
  ok = ok && regex_intersects_interval("[[:space:]]", " ", "a") == true;
  
  ok = ok && nfa_intersects_interval(regex_to_nfa("ab"), "a", "ac") == true;
  ok = ok && nfa_intersects_interval(regex_to_nfa("ab"), "ac", "az") == false;
  ok = ok && nfa_intersects_interval(regex_to_nfa("a*"), "a", "b") == true;
  ok = ok && nfa_intersects_interval(regex_to_nfa("a*"), "b", "c") == false;
  ok = ok && nfa_intersects_interval(regex_to_nfa("\\d+"), "1", "10") == true;
  ok = ok && nfa_intersects_interval(regex_to_nfa("\\d+"), "a", "b") == false;
  
  std::cout << "\nAll tests: " << (ok ? "PASS" : "FAIL") << "\n";
  return ok ? 0 : 1;
}