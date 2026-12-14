#include "re_interval.h"
#include <iostream>
#include <random>
#include <chrono>
#include <vector>

std::string result_str(std::optional<bool> r) {
  if (!r) return "nullopt";
  return *r ? "yes" : "no";
}


// Match and search expectations, produced with Python's re module (ASCII mode).
struct point_case { const char *pattern, *subject; int match, search; };
static const point_case point_cases[] = {
  {"abc", "abc", 1, 1},
  {"abc", "abd", 0, 0},
  {"abc", "xabcx", 0, 1},
  {"a.c", "abc", 1, 1},
  {"a.c", "a\nc", 0, 0},
  {"a.c", "ac", 0, 0},
  {"a*", "", 1, 1},
  {"a*", "aaa", 1, 1},
  {"a*", "b", 0, 1},
  {"a+", "", 0, 0},
  {"a+", "a", 1, 1},
  {"ab?c", "ac", 1, 1},
  {"ab?c", "abc", 1, 1},
  {"ab?c", "abbc", 0, 0},
  {"a|b", "b", 1, 1},
  {"a|b", "c", 0, 0},
  {"a|b", "xa", 0, 1},
  {"(ab)+", "abab", 1, 1},
  {"(ab)+", "aba", 0, 1},
  {"a{2,3}", "a", 0, 0},
  {"a{2,3}", "aa", 1, 1},
  {"a{2,3}", "aaa", 1, 1},
  {"a{2,3}", "aaaa", 0, 1},
  {"a{2}", "aa", 1, 1},
  {"a{2}", "aaa", 0, 1},
  {"a{2,}", "a", 0, 0},
  {"a{2,}", "aaaaa", 1, 1},
  {"ab{2}", "abb", 1, 1},
  {"ab{2}", "abab", 0, 0},
  {"[abc]", "b", 1, 1},
  {"[abc]", "z", 0, 0},
  {"[^abc]", "a", 0, 0},
  {"[^abc]", "z", 1, 1},
  {"[a-z]+", "abc", 1, 1},
  {"[a-z]+", "123", 0, 0},
  {"[b-d]a", "ca", 1, 1},
  {"[b-d]a", "ea", 0, 0},
  {"[[:digit:]]+", "12", 1, 1},
  {"[[:digit:]]+", "ab", 0, 0},
  {"\\d+", "42", 1, 1},
  {"\\d+", "4a", 0, 1},
  {"\\D", "5", 0, 0},
  {"\\D", "x", 1, 1},
  {"\\w+", "aZ_9", 1, 1},
  {"\\w+", "a-b", 0, 1},
  {"\\w", "5", 1, 1},
  {"\\w", "_", 1, 1},
  {"\\w", "-", 0, 0},
  {"\\W", "a", 0, 0},
  {"\\W", "-", 1, 1},
  {"\\s", " ", 1, 1},
  {"\\s", "\t", 1, 1},
  {"\\s", "x", 0, 0},
  {"\\S", " ", 0, 0},
  {"\\S", "x", 1, 1},
  {"\\.", ".", 1, 1},
  {"\\.", "x", 0, 0},
  {"^abc$", "abc", 1, 1},
  {"^abc$", "xabc", 0, 0},
  {"^b", "abc", 0, 0},
  {"^b", "bcd", 0, 1},
  {"c$", "abc", 0, 1},
  {"c$", "cab", 0, 0},
  {"a$b", "ab", 0, 0},
  {"a(?=b)b", "ab", 1, 1},
  {"a(?=b)b", "ac", 0, 0},
  {"a(?!b).", "ab", 0, 0},
  {"a(?!b).", "ac", 1, 1},
  {"(?<=a)b", "ab", 0, 1},
  {"(?<=a)b", "cb", 0, 0},
  {"(?<!a)b", "ab", 0, 0},
  {"(?<!a)b", "cb", 0, 1},
  {"(a)\\1", "aa", 1, 1},
  {"(a)\\1", "ab", 0, 0},
  {"\\bab\\b", "ab", 1, 1},
  {"\\bab\\b", "x ab y", 0, 1},
  {"\\bab\\b", "xab", 0, 0},
  {"a\\bb", "ab", 0, 0},
  {"(?:ab)c", "abc", 1, 1},
  {"(?<n>ab)c", "abc", 1, 1},
  {"(?<n>ab)c", "abd", 0, 0},
  {"a*?b", "aab", 1, 1},
  {"a*?b", "c", 0, 0},
  {"", "", 1, 1},
  {"", "a", 0, 1},
  {"a||b", "", 1, 1},
  {"a||b", "a", 1, 1},
  {"a||b", "b", 1, 1},
  {"a||b", "c", 0, 1},
  {"x*y*", "xxyy", 1, 1},
  {"x*y*", "yx", 0, 1},
  {"(a|ab)(c|bc)", "abc", 1, 1},
  {"(a|ab)(c|bc)", "ab", 0, 0}
};

// strings over {a,b,c, newline, a high byte} up to length n, plus the empty string
static std::vector<std::string> words(int n){
  std::vector<std::string> all{""};
  for(size_t i=0; i<all.size(); ++i){
    if((int)all[i].size()<n){ for(char c : {'a','b','c','\n','\xe9'}) all.push_back(all[i]+c); }
  }
  return all;
}
// a random pattern over {a,b,c}; assertions=true adds anchors, \b and lookarounds
static std::string random_pattern(std::mt19937 &g, int depth, bool assertions){
  auto pick=[&](int n){ return (int)(g()%n); };
  if(depth>2 || pick(3)==0){
    static const char *atoms[]={"a","b","c",".","[ab]","[^a]","[b-c]","[\\x80-\\xff]","\\W","\\n"};
    return atoms[pick(10)];
  }
  switch(pick(assertions?9:5)){
    case 0: return random_pattern(g,depth+1,assertions)+random_pattern(g,depth+1,assertions);
    case 1: return "(?:"+random_pattern(g,depth+1,assertions)+"|"+random_pattern(g,depth+1,assertions)+")";
    case 2: { static const char *q[]={"*","+","?","{2}","{1,3}","{2,}","*?"};
              return "(?:"+random_pattern(g,depth+1,assertions)+")"+q[pick(7)]; }
    case 3: return "("+random_pattern(g,depth+1,assertions)+")";
    case 4: return random_pattern(g,depth+1,assertions)+"|"+random_pattern(g,depth+1,assertions);
    case 5: return "^"+random_pattern(g,depth+1,assertions);
    case 6: return random_pattern(g,depth+1,assertions)+"$";
    case 7: return "\\b"+random_pattern(g,depth+1,assertions);
    default: return "(?="+random_pattern(g,depth+1,false)+")"+random_pattern(g,depth+1,assertions);
  }
}

static bool new_engine_tests(){
  using namespace qtl;
  int failures=0;
  auto fail=[&](const std::string &what){ if(++failures<=15) std::cout << "FAIL " << what << "\n"; };
  for(auto const &c : point_cases){
    try{
      nfa n=regex_to_nfa(c.pattern);
      if(nfa_match(n,c.subject)!=(bool)c.match) fail(std::string("match /")+c.pattern+"/ \""+c.subject+"\"");
      if(nfa_search(n,c.subject)!=(bool)c.search) fail(std::string("search /")+c.pattern+"/ \""+c.subject+"\"");
    }catch(std::exception const &e){ fail(std::string("threw on /")+c.pattern+"/: "+e.what()); }
  }
  // invalid patterns are errors, not crashes or guesses
  for(const char *p : {"(", ")", "*a", "[a", "a**", "a{3,2}", "[z-a]", "(?<n", "a\\"}){
    try{ regex_to_nfa(p); fail(std::string("accepted invalid /")+p+"/"); }catch(std::exception const &){}
  }
  // large and nested input must end in a result or an error
  for(const std::string &p : {std::string(20000,'a'), std::string(5000,'(')+"a"+std::string(5000,')'), std::string("a{100000}"), std::string("(?:a{1000}){1000}")}){
    try{ nfa n=regex_to_nfa(p); nfa_match(n,"a"); }catch(std::exception const &){}
  }
  try{ // exponential for a naive backtracker
    nfa n=regex_to_nfa("(a*)*b");
    if(nfa_match(n,std::string(2000,'a'))) fail("(a*)*b matched a run of a");
  }catch(std::exception const &e){ fail(std::string("(a*)*b threw: ")+e.what()); }
  // bytes above 127
  if(!nfa_match(regex_to_nfa("[\x80-\xff]+"),"\xc3\xa9")) fail("high-byte class");
  if(!nfa_match(regex_to_nfa(".."),"\xc3\xa9")) fail(". against two high bytes");
  // JavaScript: a back-reference to a group that did not take part matches empty
  if(!nfa_match(regex_to_nfa("(x)y|a\\1"),"a")) fail("unset back-reference");
  // other dialects keep working
  if(!nfa_match(regex_to_nfa("a+b|c",std::regex::extended),"aab")) fail("extended");
  if(!nfa_match(regex_to_nfa("\\(ab\\)*c+",std::regex::basic),"ababc+")) fail("basic: + is literal");
  if(!nfa_match(regex_to_nfa("x\ny",std::regex::grep),"y")) fail("grep: newline is alternation");

  // random patterns: match/search against std::regex, ranges against enumeration
  std::mt19937 g(12345);
  const auto all=words(4);
  int compared=0, ranges=0, noes=0;
  for(int i=0;i<1500;++i){
    const bool assertions=i%3==0;
    const std::string p=random_pattern(g,0,assertions);
    nfa n; std::regex ref;
    try{ n=regex_to_nfa(p); }catch(std::exception const &e){ fail("threw on /"+p+"/: "+e.what()); continue; }
    try{ ref=std::regex(p); }catch(std::exception const &){ continue; }
    std::vector<bool> m(all.size());
    for(size_t k=0;k<all.size();++k){
      m[k]=nfa_match(n,all[k]);
      if(k<156){ // up to length 3: std::regex backtracks
        try{
          ++compared;
          if(m[k]!=std::regex_match(all[k],ref)) fail("match vs std::regex /"+p+"/ \""+all[k]+"\"");
          if(nfa_search(n,all[k])!=std::regex_search(all[k],ref)) fail("search vs std::regex /"+p+"/ \""+all[k]+"\"");
        }catch(std::regex_error const &){}
      }
    }
    for(int j=0;j<20;++j){
      std::string lo=all[g()%all.size()], hi=all[g()%all.size()];
      if(hi<lo) std::swap(lo,hi);
      // a third of the ranges have no upper bound: what MATCH pruning passes for
      // every upper child of a split
      const bool unbounded=g()%3==0;
      if(unbounded) hi.clear();
      const bool locl=g()%2, hicl=!unbounded && (g()%2 || hi.empty());
      bool any=false;
      for(size_t k=0;k<all.size();++k){
        const std::string &w=all[k];
        if(m[k] && (locl? w>=lo : w>lo) && (unbounded || (hicl? w<=hi : w<hi))){ any=true; break; }
      }
      const bool may=nfa_intersects_interval(n,lo,hi,locl,hicl);
      ++ranges; noes+=!may;
      if(any && !may) fail("range said NO for /"+p+"/ "+(locl?"[":"(")+lo+","+hi+(hicl?"]":")"));
    }
  }
  // back-references take the other matcher: compare those too
  int refs=0;
  for(int i=0;i<300;++i){
    // (?:...) keeps the middle part from splitting the pattern, so group 1 is
    // always set where \1 is reached: std::regex differs on unset groups
    const std::string p="("+random_pattern(g,2,false)+"|"+random_pattern(g,2,false)+")(?:"+random_pattern(g,2,false)+")\\1";
    nfa n; std::regex ref;
    try{ n=regex_to_nfa(p); ref=std::regex(p); }catch(std::exception const &e){ fail("threw on /"+p+"/: "+e.what()); continue; }
    for(size_t k=0;k<156;++k){
      ++refs;
      if(nfa_match(n,all[k])!=std::regex_match(all[k],ref)) fail("back-reference match /"+p+"/ \""+all[k]+"\"");
      if(nfa_search(n,all[k])!=std::regex_search(all[k],ref)) fail("back-reference search /"+p+"/ \""+all[k]+"\"");
      if(nfa_match(n,all[k]) && !nfa_intersects_interval(n,all[k],all[k],true,true)) fail("range said NO for /"+p+"/ at \""+all[k]+"\"");
    }
  }
  std::cout << "back-reference comparisons: " << refs << "\n";
  // time on long rows, and a back-reference search that must stop, not overflow
  for(int len : {1000,2000,4000}){
    const std::string as(len,'a');
    const auto t0=std::chrono::steady_clock::now();
    if(!nfa_search(regex_to_nfa("(?<=a)b"),as+"b")) fail("long lookbehind search");
    if(nfa_match(regex_to_nfa(".*(?<=x)y"),as)) fail("long lookbehind match");
    if(nfa_match(regex_to_nfa("(?=a*b).*"),as)) fail("long lookahead match");
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    std::cout << "lookarounds over " << len << " bytes: " << ms << " ms\n";
  }
  try{ nfa_match(regex_to_nfa("(a)\\1.*"),std::string(100000,'a')); std::cout << "long back-reference: matched\n"; }
  catch(std::exception const &){ std::cout << "long back-reference: refused\n"; }
  std::cout << "engine tests: " << sizeof(point_cases)/sizeof(point_cases[0]) << " table cases, " << compared
            << " comparisons with std::regex, " << ranges << " ranges (" << noes << " ruled out), "
            << failures << " failures\n";
  return failures==0;
}

int main() {
  using namespace qtl;
  
  std::cout << "=== Basic regex tests ===\n";
  std::cout << "\"a\" intersects [\"a\", \"b\"): " << result_str(regex_intersects_interval("a", "a", "b")) << "\n";
  std::cout << "\"a*\" intersects [\"a\", \"b\"): " << result_str(regex_intersects_interval("a*", "a", "b")) << "\n";
  std::cout << "\"(a|b)*\" intersects [\"aa\", \"ac\"): " << result_str(regex_intersects_interval("(a|b)*", "aa", "ac")) << "\n";
  std::cout << "\"ab\" intersects [\"a\", \"ac\"): " << result_str(regex_intersects_interval("ab", "a", "ac")) << "\n";
  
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
  std::cout << "\"a(?=b)\" intersects [\"ab\", \"ac\"): " << result_str(regex_intersects_interval("a(?=b)", "ab", "ac")) << "\n";
  std::cout << "\"a(?=b)\" intersects [\"ac\", \"ad\"): " << result_str(regex_intersects_interval("a(?=b)", "ac", "ad")) << " (maybe due to partial impl)\n";
  std::cout << "(?=a)b intersects [ab, ac): " << result_str(regex_intersects_interval("(?=a)b", "ab", "ac")) << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Negative lookahead tests ===\n";
  std::cout << "a(?!b) intersects [ac, ad): " << result_str(regex_intersects_interval("a(?!b)", "ac", "ad")) << " (maybe due to partial impl)\n";
  std::cout << "a(?!b) intersects [ab, ac): " << result_str(regex_intersects_interval("a(?!b)", "ab", "ac")) << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Positive lookbehind tests ===\n";
  std::cout << "(?<=a)b intersects [ab, ac): " << result_str(regex_intersects_interval("(?<=a)b", "ab", "ac")) << " (maybe due to partial impl)\n";
  std::cout << "(?<=a)b intersects [bb, bc): " << result_str(regex_intersects_interval("(?<=a)b", "bb", "bc")) << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Negative lookbehind tests ===\n";
  std::cout << "(?<!a)b intersects [bb, bc): " << result_str(regex_intersects_interval("(?<!a)b", "bb", "bc")) << " (maybe due to partial impl)\n";
  std::cout << "(?<!a)b intersects [ab, ac): " << result_str(regex_intersects_interval("(?<!a)b", "ab", "ac")) << " (maybe due to partial impl)\n";
  
  std::cout << "\n=== Word boundary tests ===\n";
  std::cout << "\\bword\\b intersects [word, wordz): " << result_str(regex_intersects_interval("\\bword\\b", "word", "wordz")) << "\n";
  std::cout << "\\bword\\b intersects [aword, awordz): " << result_str(regex_intersects_interval("\\bword\\b", "aword", "awordz")) << "\n";
  std::cout << "\\bword intersects [word, xword): " << result_str(regex_intersects_interval("\\bword", "word", "xword")) << "\n";
  std::cout << "word\\b intersects [word, word): " << result_str(regex_intersects_interval("word\\b", "word", "word")) << "\n";
  std::cout << "\\Bword intersects [aword, bword): " << result_str(regex_intersects_interval("\\Bword", "aword", "bword")) << "\n";
  
  std::cout << "\n=== Backreference tests ===\n";
  std::cout << "(a)\\1 intersects [aa, ab): " << result_str(regex_intersects_interval("(a)\\1", "aa", "ab")) << "\n";
  std::cout << "(a)\\1 intersects [ab, ac): " << result_str(regex_intersects_interval("(a)\\1", "ab", "ac")) << "\n";
  std::cout << "(ab)\\1 intersects [abab, abac): " << result_str(regex_intersects_interval("(ab)\\1", "abab", "abac")) << "\n";
  
  std::cout << "\n=== Non-capturing group tests ===\n";
  std::cout << "(?:a|b)* intersects [aa, ab): " << result_str(regex_intersects_interval("(?:a|b)*", "aa", "ab")) << "\n";
  std::cout << "(?:a|b)+ intersects [a, b): " << result_str(regex_intersects_interval("(?:a|b)+", "a", "b")) << "\n";
  
  std::cout << "\n=== Named character class tests ===\n";
  std::cout << "[[:alpha:]] intersects [a, b): " << result_str(regex_intersects_interval("[[:alpha:]]", "a", "b")) << "\n";
  std::cout << "[[:digit:]] intersects [1, 2): " << result_str(regex_intersects_interval("[[:digit:]]", "1", "2")) << "\n";
  std::cout << "[[:alnum:]] intersects [a, b): " << result_str(regex_intersects_interval("[[:alnum:]]", "a", "b")) << "\n";
  std::cout << "[[:space:]] intersects [ , a): " << result_str(regex_intersects_interval("[[:space:]]", " ", "a")) << "\n";
  
  bool ok = true;
  // Fail only on a wrong DEFINITE answer: "unknown" (nullopt) is always allowed,
  // and counted separately as a measure of precision.
  int unknown = 0, checked = 0;
  auto check = [&](const char* name, std::optional<bool> result, bool expected) {
    ++checked;
    if (!result) { ++unknown; return true; }
    if (*result == expected) return true;
    std::cout << "WRONG range answer for " << name << ": " << result_str(result) << "\n";
    return false;
  };
  
  ok = ok && check("a", regex_intersects_interval("a", "a", "b"), true);
  ok = ok && check("a*", regex_intersects_interval("a*", "a", "b"), true);
  ok = ok && check("(a|b)*", regex_intersects_interval("(a|b)*", "aa", "ac"), true);
  ok = ok && check("ab", regex_intersects_interval("ab", "a", "ac"), true);
  ok = ok && check("a+", regex_intersects_interval("a+", "a", "b", std::regex::extended), true);
  ok = ok && check("\\d", regex_intersects_interval("\\d", "1", "5", std::regex::ECMAScript), true);
  ok = ok && check("\\d", regex_intersects_interval("\\d", "a", "b", std::regex::ECMAScript), false);
  ok = ok && check("[0-9]", regex_intersects_interval("[0-9]", "1", "5", std::regex::ECMAScript), true);
  ok = ok && check("[a-z]", regex_intersects_interval("[a-z]", "a", "c", std::regex::ECMAScript), true);
  
  // Corrected 2026-12-14: the range question is about strings the pattern matches
  // WHOLE (what MATCH asks). Read so, these match nothing, or only a string
  // outside the range; the old expectations followed an engine that consumed
  // characters inside zero-width assertions.
  ok = ok && check("a(?=b)", regex_intersects_interval("a(?=b)", "ab", "ac"), false); // matches nothing
  ok = ok && check("a(?=b)", regex_intersects_interval("a(?=b)", "ac", "ad"), false);
  ok = ok && check("(?=a)b", regex_intersects_interval("(?=a)b", "ab", "ac"), false); // matches nothing

  ok = ok && check("a(?!b)", regex_intersects_interval("a(?!b)", "ac", "ad"), false);
  ok = ok && check("a(?!b)", regex_intersects_interval("a(?!b)", "ab", "ac"), false); // matches only "a"
  
  ok = ok && check("(?<=a)b", regex_intersects_interval("(?<=a)b", "ab", "ac"), false); // matches nothing
  ok = ok && check("(?<=a)b", regex_intersects_interval("(?<=a)b", "bb", "bc"), false);
  ok = ok && check("(?<!a)b", regex_intersects_interval("(?<!a)b", "bb", "bc"), false); // matches only "b"
  ok = ok && check("(?<!a)b", regex_intersects_interval("(?<!a)b", "ab", "ac"), false);
  
  ok = ok && check("\\bword\\b", regex_intersects_interval("\\bword\\b", "word", "wordz"), true);
  ok = ok && check("\\bword\\b", regex_intersects_interval("\\bword\\b", "aword", "awordz"), false);
  ok = ok && check("\\bword", regex_intersects_interval("\\bword", "word", "xword"), true);
  
  ok = ok && check("(?:a|b)*", regex_intersects_interval("(?:a|b)*", "aa", "ab"), true);
  ok = ok && check("(?:a|b)+", regex_intersects_interval("(?:a|b)+", "a", "b"), true);
  
  ok = ok && check("[[:alpha:]]", regex_intersects_interval("[[:alpha:]]", "a", "b"), true);
  ok = ok && check("[[:digit:]]", regex_intersects_interval("[[:digit:]]", "1", "2"), true);
  ok = ok && check("[[:alnum:]]", regex_intersects_interval("[[:alnum:]]", "a", "b"), true);
  ok = ok && check("[[:space:]]", regex_intersects_interval("[[:space:]]", " ", "a"), true);
  
  std::cout << "range checks: " << checked << ", answered unknown: " << unknown << "\n";
  ok = new_engine_tests() && ok;
  std::cout << "\nAll tests: " << (ok ? "PASS" : "FAIL") << "\n";
  return ok ? 0 : 1;
}