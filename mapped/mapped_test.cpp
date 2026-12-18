// mapped_test: a dtree store built in a memory-mapped file, then opened and searched at once by another process.
//
//   mapped_test FILE [ROWS]          builds the store in FILE, then runs "check" in a new process (the usual test)
//   mapped_test build FILE ROWS      inserts ROWS generated rows and runs the queries (which may split leaves), then closes
//   mapped_test check FILE ROWS      opens FILE read-only, runs the same queries, compares every answer with a brute-force one,
//                                    and checks that the file's bytes did not change
// Exit status 0 when every answer is right. See mapped/README.md.
#include "store.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
using namespace std; using S = qtl::store;
static double now() { return chrono::duration<double>(chrono::steady_clock::now().time_since_epoch()).count(); }
static string word(unsigned long i) { unsigned long x = i * 2654435761ul + 12345; string w; int n = 3 + x % 6; for (int k = 0; k < n; k++) { x = x * 6364136223846793005ul + 1442695040888963407ul; w += char('a' + (x >> 33) % 26); } return w; }
static vector<pair<string, string>> rowsOf(long n) { vector<pair<string, string>> r; for (long i = 0; i < n; i++) r.push_back({word(i), to_string(i % 1000)}); return r; }
static qtl::expr lit(const string& s) { return qtl::expr(qtl::op::lit, qtl::interval(lex::scalar(s))); }
static qtl::expr col(int i) { return qtl::expr(qtl::op::column, to_string(i)); }
struct Q { string name; qtl::expr e; bool (*f)(const pair<string, string>&); };
static vector<Q> queries() {
    auto c0 = col(0), c1 = col(1);
    auto eq = [&](qtl::expr c, string v) { return qtl::expr(qtl::op::equal_to, {c, lit(v)}); };
    auto ge = [&](qtl::expr c, string v) { return qtl::expr(qtl::op::greater_equal, {c, lit(v)}); };
    auto lt = [&](qtl::expr c, string v) { return qtl::expr(qtl::op::less, {c, lit(v)}); };
    auto AND = [](qtl::expr a, qtl::expr b) { return qtl::expr(qtl::op::logical_and, {a, b}); };
    auto OR = [](qtl::expr a, qtl::expr b) { return qtl::expr(qtl::op::logical_or, {a, b}); };
    return {
        {"word == " + word(7), eq(c0, word(7)), [](auto& r) { return r.first == word(7); }},
        {"word == zzzzzzzzz (none)", eq(c0, "zzzzzzzzz"), [](auto& r) { return r.first == "zzzzzzzzz"; }},
        {"word >= q && word < qb", AND(ge(c0, "q"), lt(c0, "qb")), [](auto& r) { return r.first >= "q" && r.first < "qb"; }},
        {"word < ab || word >= zy", OR(lt(c0, "ab"), ge(c0, "zy")), [](auto& r) { return r.first < "ab" || r.first >= "zy"; }},
        {"number == 42", eq(c1, "42"), [](auto& r) { return r.second == "42"; }},
        {"number == 42 && word < m", AND(eq(c1, "42"), lt(c0, "m")), [](auto& r) { return r.second == "42" && r.first < "m"; }},
        {"word >= m (half)", ge(c0, "m"), [](auto& r) { return r.first >= "m"; }},
    };
}
static int run(S& db, long n, bool report) {
    auto rows = rowsOf(n); int bad = 0; double total = 0;
    for (auto& q : queries()) {
        multiset<pair<string, string>> want, got; for (auto& r : rows) if (q.f(r)) want.insert(r);
        double t = now(); for (auto r : db[q.e]) { lex::string a = r[0], b = r[1]; got.insert({(string) a, (string) b}); } t = now() - t; total += t;
        bool ok = want == got; bad += !ok;
        if (report) printf("  %-30s %7zu rows  %9.3f ms  %s\n", q.name.c_str(), got.size(), t * 1e3, ok ? "right" : "WRONG");
    }
    if (report) printf("  queries %.3f ms in all, %d wrong\n", total * 1e3, bad);
    return bad;
}
static unsigned long fileHash(const char* f) { ifstream i(f, ios::binary); unsigned long h = 1469598103934665603ul; char b[65536]; while (i.read(b, sizeof b) || i.gcount()) for (streamsize k = 0; k < i.gcount(); k++) h = (h ^ (unsigned char) b[k]) * 1099511628211ul; return h; }
int main(int c, char** v) {
    if (c < 2) { fprintf(stderr, "usage: mapped_test FILE [ROWS] | build FILE ROWS | check FILE ROWS\n"); return 2; }
    string m = v[1];
    try {
        if (m == "build") {
            long n = atol(v[3]); double t = now(); S::create(v[2]); S db;
            for (auto& [w, k] : rowsOf(n)) db[qtl::row()] = qtl::row{lex::scalar(w), lex::scalar(k)};
            printf("build: %ld rows inserted in %.2f s\n", n, now() - t);
#ifdef SORTED
            t = now(); S::sort_leaves(); printf("build: leaves sorted in %.2f s\n", now() - t);
#endif
            printf("build: queries in the writable file (they may split leaves; the splits are kept in the file)\n"); int bad = run(db, n, true);
            printf("build: %zu vertices\n", S::root.m->size()); t = now(); S::close(); printf("build: closed in %.2f s\n", now() - t); return bad ? 1 : 0;
        }
        if (m == "check") {
            long n = atol(v[3]); unsigned long h0 = fileHash(v[2]); double t = now(); S::open(v[2]); printf("check: opened in %.3f ms, %zu vertices\n", (now() - t) * 1e3, S::root.m->size());
            S db; printf("check: queries, first time\n"); int bad = run(db, n, true); printf("check: queries, again\n"); bad += run(db, n, true);
            S::close(); bool same = fileHash(v[2]) == h0; printf("check: file %s by the queries\n", same ? "unchanged" : "CHANGED"); return bad || !same ? 1 : 0;
        }
        // the usual test: build in this process, check in a new one
        string n = c > 2 ? v[2] : "20000"; ::unlink(v[1]); fflush(stdout);
        pid_t p = fork(); if (!p) { execl("/proc/self/exe", v[0], "build", v[1], n.c_str(), (char*) 0); execlp(v[0], v[0], "build", v[1], n.c_str(), (char*) 0); _exit(127); }
        int s; waitpid(p, &s, 0); if (!WIFEXITED(s) || WEXITSTATUS(s)) { printf("build failed (status %d)\n", s); return 1; }
        p = fork(); if (!p) { execl("/proc/self/exe", v[0], "check", v[1], n.c_str(), (char*) 0); execlp(v[0], v[0], "check", v[1], n.c_str(), (char*) 0); _exit(127); }
        waitpid(p, &s, 0); bool ok = WIFEXITED(s) && !WEXITSTATUS(s); printf("%s\n", ok ? "PASS" : "FAIL"); return ok ? 0 : 1;
    } catch (exception& e) { printf("error: %s\n", e.what()); return 1; }
}
