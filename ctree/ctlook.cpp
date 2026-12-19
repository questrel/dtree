// ctlook: ctree word lookups alone, for timing and profiling. ctlook FILE.ctree WORDS REPS: each word (a trailing * = prefix) looked
// up REPS times as ctfts does (column 0 == word, or a prefix range; column 1 read with integer()). Prints rows and ns per row.
#include "ctree.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <vector>
int main(int c, char **v) {
  if (c < 4) { fprintf(stderr, "usage: ctlook FILE WORDS REPS\n"); return 2; }
  ctree::table t(v[1], true); std::vector<std::string> w; { std::ifstream f(v[2]); std::string l; while (f >> l) w.push_back(l); }
  int reps = atoi(v[3]); size_t rows = 0; uint64_t sum = 0; std::vector<uint32_t> o; o.reserve(1 << 20);
  auto t0 = std::chrono::steady_clock::now();
  for (int r = 0; r < reps; ++r)
    for (const auto &x : w) {
      ctree::col c0(0); bool pre = x.back() == '*'; std::string s = pre ? x.substr(0, x.size() - 1) : x;
      ctree::expr e = pre ? ((c0 >= s) && (c0 < s + "\x7f")) : (c0 == s);
      o.clear(); t.search(e, [&](const ctree::table::row_ref &q) { o.push_back((uint32_t)q.integer(1)); });
      rows += o.size(); for (auto y : o) sum += y;
    }
  double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  printf("%zu lookups, %zu rows, %.3f ms per pass, %.2f ns per row (check %llu)\n", w.size() * reps, rows, s * 1e3 / reps, s * 1e9 / rows, (unsigned long long)sum);
}
