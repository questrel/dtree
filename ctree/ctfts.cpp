// ctfts: our full-text search (eb15/srch.inc, as in dtree/shm/dtfts_prof.cpp) with the index lookup switchable between mkidx's
// inverted index and ctree, for the same speed test as dtree's. ctree holds one row per posting, (word, record number), the words
// folded as in mkidx, the record number as an integer.
// usage: ctfts IDXROOT QUERIES [--build-file F | --use-file F]
//   no option: the table is built in memory; --build-file: built in file F (removed first) through shared_memory_allocator;
//   --use-file: F is opened (mapped) as it is and searched, and every row in it is checked against our index.
#include "ctree.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_set>
#include "searchfold.h"
using namespace std; namespace fs = filesystem;
static fs::path ROOT;
static void sendAll(int, const char*, size_t) {}
static string decode(const string& s) { string o; for (size_t i = 0; i < s.size(); i++) if (s[i] == '%' && i + 2 < s.size()) { o += (char) strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += s[i]; return o; }
#include "srch_sw.inc"
static double now() { return chrono::duration<double>(chrono::steady_clock::now().time_since_epoch()).count(); }
static long rssMB() { ifstream f("/proc/self/status"); string l; while (getline(f, l)) if (!l.compare(0, 6, "VmRSS:")) return atol(l.c_str() + 6) / 1024; return 0; }

static unique_ptr<ctree::table> CT; static double LOOKT = 0;
static vector<uint32_t> ctLookup(const string& w, bool prefix) {
    double t = now(); vector<uint32_t> o; ctree::col c0(0);
    ctree::expr e = prefix ? ((c0 >= w) && (c0 < w + "\x7f")) : (c0 == w);
    CT->search(e, [&](const ctree::table::row_ref& r) { o.push_back((uint32_t) r.integer(1)); });
    // One word's rows come in record order (the run is sorted by word, then record), so only a prefix (several words) is sorted.
    if (prefix) { sort(o.begin(), o.end()); o.erase(unique(o.begin(), o.end()), o.end()); }
    LOOKT += now() - t; return o;
}
static vector<uint32_t> ourLookup(const string& w, bool prefix) { double t = now(); auto o = idxLookup(w, prefix); LOOKT += now() - t; return o; }

int main(int c, char** v) {
    if (c < 3) { cerr << "usage: ctfts IDXROOT QUERIES [--build-file F | --use-file F]\n"; return 2; }
    ROOT = v[1]; loadSearch(); if (!NREC) { cerr << "no index under " << v[1] << "\n"; return 1; }
    string buildTo, useFile; for (int i = 3; i + 1 < c; i++) { if (!strcmp(v[i], "--build-file")) buildTo = v[++i]; else if (!strcmp(v[i], "--use-file")) useFile = v[++i]; }
    vector<string> qs; { ifstream f(v[2]); string l; while (getline(f, l)) if (!l.empty()) qs.push_back(l); }
    vector<uint32_t> p; size_t rows = 0; long m0 = rssMB(); double t = now();
    if (!useFile.empty()) {
        CT.reset(new ctree::table(useFile, true)); printf("opened %s in %.3f ms: %zu rows\n", useFile.c_str(), (now() - t) * 1e3, CT->size());
    } else {
        if (!buildTo.empty()) { remove(buildTo.c_str()); CT.reset(new ctree::table(buildTo)); } else CT.reset(new ctree::table());
        vector<ctree::table::erow> all;
        for (size_t i = 0; i < NW; i++) { p.clear(); decodePost(i, p); string w = wordAt(i); for (uint32_t r : p) all.push_back(ctree::table::encode({w, (int64_t) r})); rows += p.size(); }
        double t1 = now(); CT->bulk_load(all); double t2 = now();
        printf("records %zu  words %zu  rows %zu | ctree load %.2f s (encode %.2f s, sort and build %.2f s), %s, memory +%ld MB | our index files %.1f MB\n",
               NREC, NW, rows, t2 - t, t1 - t, t2 - t1, buildTo.empty() ? "in memory" : ("in " + buildTo).c_str(), rssMB() - m0, (WB.n + WO.n + PB.n + PO.n) / 1e6);
        all.clear(); all.shrink_to_fit();
    }
    fflush(stdout);
    double ours = 0, cts = 0, cts2 = 0; int bad = 0;
    for (const string& q : qs) {
        string tgt = "/search?q="; char h[4]; for (unsigned char ch : q) { snprintf(h, 4, "%%%02X", ch); tgt += h; }
        lookup = ourLookup; LOOKT = 0; string a = doSearch(tgt); double la = LOOKT;
        lookup = ctLookup; LOOKT = 0; string b = doSearch(tgt); double lb = LOOKT; LOOKT = 0; string b2 = doSearch(tgt); double lc = LOOKT;
        ours += la; cts += lb; cts2 += lc; bool same = a == b && a == b2; bad += !same; size_t tot = a.find("\"total\":");
        printf("%-34s %8ld hits  ours %10.3f ms  ctree %10.3f ms  repeat %10.3f ms  %s\n", q.c_str(), atol(a.c_str() + tot + 8), la * 1e3, lb * 1e3, lc * 1e3, same ? "same" : "DIFFERENT"); fflush(stdout);
    }
    printf("TOTAL %zu queries: ours %.3f ms, ctree %.3f ms, repeat %.3f ms, different answers %d\n", qs.size(), ours * 1e3, cts * 1e3, cts2 * 1e3, bad);
    if (!useFile.empty()) { // every row in the file against our index
        t = now(); vector<pair<string, int64_t>> a, b;
        for (size_t i = 0; i < NW; i++) { p.clear(); decodePost(i, p); for (uint32_t r : p) a.push_back({wordAt(i), r}); }
        CT->search(ctree::expr::all(), [&](const ctree::table::row_ref& r) { b.push_back({string(r.text(0)), get<int64_t>(r[1])}); });
        sort(a.begin(), a.end()); sort(b.begin(), b.end());
        printf("all rows: %zu in the file, %zu expected, %s (%.1f s)\n", b.size(), a.size(), a == b ? "identical" : "DIFFERENT", now() - t);
    }
    long m1 = rssMB(); CT.reset(); printf("memory at the end %ld MB\n", m1);
}
