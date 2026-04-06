#include "re_interval.h"
#include <iostream>
#include <random>
#include <vector>
#include <chrono>
#include <set>

using namespace qtl;

struct TestCase {
  std::string regex;
  std::string lo;
  std::string hi;
  bool expected;
};

std::mt19937 rng(std::random_device{}());

std::string random_string(int len) {
  const char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  std::uniform_int_distribution<> dist(0, sizeof(chars) - 2);
  std::string s;
  for (int i = 0; i < len; i++) {
    s += chars[dist(rng)];
  }
  return s;
}

std::string random_regex_simple() {
  std::vector<std::string> patterns = {
    "a", "b", "c", "ab", "abc", "a*", "b*", "a+b", "a?b",
    "[abc]", "[a-z]", "[A-Z]", "[0-9]",
    "\\d", "\\w", "\\s", "\\D", "\\W",
    "a|b", "b|c", "a|b|c",
    "(a)", "(ab)", "(a|b)",
    "a{2}", "a{3}", "a{1,3}",
    ".*", ".+", ".?",
    "^a", "a$",
    "a*b*", "a+b+",
  };
  std::uniform_int_distribution<> dist(0, patterns.size() - 1);
  return patterns[dist(rng)];
}

std::string random_regex_with_lookaround() {
  std::vector<std::string> patterns = {
    "(?=a)b", "(?=ab)c", "(?=a).",
    "(?!a)b", "(?!ab)c", "(?!a).",
    "(?<=a)b", "(?<=ab)c", "(?<=a).",
    "(?<!a)b", "(?<!ab)c", "(?<!a).",
  };
  std::uniform_int_distribution<> dist(0, patterns.size() - 1);
  return patterns[dist(rng)];
}

std::pair<std::string, std::string> random_interval() {
  int len1 = std::uniform_int_distribution<>(1, 4)(rng);
  std::string lo = random_string(len1);
  std::string hi = lo;
  // Make hi slightly larger
  if (hi.empty() || hi.back() < 'z') {
    hi += 'a';
  } else {
    hi.back()++;
  }
  return {lo, hi};
}

bool test_basic_regex(const std::string& regex, const std::string& lo, const std::string& hi) {
  try {
    return regex_intersects_interval(regex, lo, hi);
  } catch (...) {
    return false;
  }
}

void run_tests(int count) {
  int passed = 0;
  int failed = 0;
  int errors = 0;
  
  std::cout << "Running " << count << " fuzz tests...\n";
  
  for (int i = 0; i < count; i++) {
    std::string regex;
    std::uniform_int_distribution<> type_dist(0, 2);
    int type = type_dist(rng);
    
    if (type == 0) {
      regex = random_regex_simple();
    } else if (type == 1) {
      regex = random_regex_with_lookaround();
    } else {
      regex = random_regex_simple() + random_regex_simple();
    }
    
    auto interval = random_interval();
    std::string lo = interval.first;
    std::string hi = interval.second;
    
    try {
      bool result = regex_intersects_interval(regex, lo, hi);
      passed++;
    } catch (const std::exception& e) {
      errors++;
      if (errors <= 5) {
        std::cout << "Error with regex '" << regex << "' [" << lo << ", " << hi << "]: " << e.what() << "\n";
      }
    } catch (...) {
      errors++;
      if (errors <= 5) {
        std::cout << "Unknown error with regex '" << regex << "' [" << lo << ", " << hi << "]\n";
      }
    }
    
    if ((i + 1) % 1000 == 0) {
      std::cout << "  Progress: " << (i + 1) << "/" << count 
                << " (passed: " << passed << ", errors: " << errors << ")\n";
    }
  }
  
  std::cout << "\n=== Results ===\n";
  std::cout << "Passed: " << passed << "\n";
  std::cout << "Errors: " << errors << "\n";
  std::cout << "Total: " << count << "\n";
}

void test_known_cases() {
  std::vector<TestCase> tests = {
    // Basic regex tests
    {"a", "a", "b", true},
    {"b", "a", "b", true},
    {"c", "a", "b", false},
    {"ab", "ab", "ac", true},
    {"abc", "abd", "abe", false},
    
    // Character classes
    {"[abc]", "a", "d", true},
    {"[a-z]", "a", "b", true},
    {"[0-9]", "0", "1", true},
    
    // Quantifiers
    {"a*", "a", "b", true},
    {"a+", "a", "b", true},
    {"a?", "a", "b", true},
    {"a{2}", "aa", "ab", true},
    {"a{2,4}", "aa", "aaa", true},
    
    // Alternation
    {"a|b", "a", "b", true},
    {"a|b|c", "c", "d", true},
    
    // Anchors
    {"^a", "a", "b", true},
    {"a$", "a", "b", true},
    {"^a$", "a", "b", true},
    
    // Positive lookahead
    {"(?=a)b", "ab", "ac", true},
    {"(?=a)b", "bb", "bc", false},
    {"(?=ab)c", "abc", "abd", true},
    
    // Negative lookahead
    {"(?!a)b", "ab", "ac", false},
    {"(?!a)b", "bb", "bc", true},
    
    // Positive lookbehind
    {"(?<=a)b", "ab", "ac", true},
    {"(?<=a)b", "bb", "bc", false},
    {"(?<=ab)c", "abc", "abd", true},
    
    // Negative lookbehind
    {"(?<!a)b", "ab", "ac", false},
    {"(?<!a)b", "bb", "bc", true},
    {"(?<!a)b", "cb", "cc", true},
    {"(?<!a)b", "b", "c", true},
    
    // Complex combinations
    {"(?=a)(?<=b)c", "bc", "bd", false},  // no string satisfies both
    {"(?=a)|(?<=b)c", "ac", "ad", true},
    {"(?=a).*b", "ab", "ac", true},
    {"(?<!x).*b", "ab", "ac", true},
    {"^a(?=b)c$", "abc", "abd", true},
  };
  
  int passed = 0;
  int failed = 0;
  
  std::cout << "=== Known test cases ===\n";
  for (const auto& test : tests) {
    try {
      bool result = regex_intersects_interval(test.regex, test.lo, test.hi);
      if (result == test.expected) {
        std::cout << "PASS: /" << test.regex << "/ [" << test.lo << ", " << test.hi << "] = " << result << "\n";
        passed++;
      } else {
        std::cout << "FAIL: /" << test.regex << "/ [" << test.lo << ", " << test.hi << "] = " 
                  << result << " (expected " << test.expected << ")\n";
        failed++;
      }
    } catch (const std::exception& e) {
      std::cout << "ERROR: /" << test.regex << "/ [" << test.lo << ", " << test.hi << "]: " << e.what() << "\n";
      failed++;
    }
  }
  
  std::cout << "\nPassed: " << passed << ", Failed: " << failed << "\n";
}

void test_longer_strings() {
  std::vector<TestCase> tests = {
    // Longer strings with lookbehind
    {"(?<!a).*", "aaa", "aaz", true},  // any string not starting with 'a'
    {"(?<=a).*", "aaa", "aab", true},  // string starting with 'a'
    {"(?<=ab).*", "abc", "abd", true},
    {"(?<!ab).*", "abc", "abd", false},
    
    // Multi-character patterns with lookbehind
    {"(?<=aa)a", "aaa", "aab", true},
    {"(?<!aa)a", "aaa", "aab", false},
    {"(?<=aa)a", "baa", "bab", false},
    {"(?<!aa)a", "baa", "bab", true},
    
    // Complex patterns
    {"a(?=b)c(?=d)e", "abcde", "abcdf", true},
    {"a(?=b)c(?=d)e", "abced", "abcef", false},
    {"a(?!b)c", "abc", "abd", false},
    {"a(?!b)c", "adc", "add", true},
    
    // Lookahead with anchors
    {"^(?=a)b", "ab", "ac", true},
    {"^(?!a)b", "ab", "ac", false},
    {"(?<=a)^b", "ab", "ac", true},
    {"(?<!a)^b", "ab", "ac", false},
  };
  
  int passed = 0;
  int failed = 0;
  
  std::cout << "\n=== Longer string tests ===\n";
  for (const auto& test : tests) {
    try {
      bool result = regex_intersects_interval(test.regex, test.lo, test.hi);
      if (result == test.expected) {
        std::cout << "PASS: /" << test.regex << "/ [" << test.lo << ", " << test.hi << "] = " << result << "\n";
        passed++;
      } else {
        std::cout << "FAIL: /" << test.regex << "/ [" << test.lo << ", " << test.hi << "] = " 
                  << result << " (expected " << test.expected << ")\n";
        failed++;
      }
    } catch (const std::exception& e) {
      std::cout << "ERROR: /" << test.regex << "/ [" << test.lo << ", " << test.hi << "]: " << e.what() << "\n";
      failed++;
    }
  }
  
  std::cout << "\nPassed: " << passed << ", Failed: " << failed << "\n";
}

int main() {
  std::cout << "=== Fuzz Testing regex_intersects_interval ===\n\n";
  
  test_known_cases();
  test_longer_strings();
  
  std::cout << "\n=== Running fuzz tests ===\n";
  run_tests(10000);
  
  return 0;
}