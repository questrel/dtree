// ctcrash: ctree's transactions against crashes, and against readers in other processes.
// usage: ctcrash kill ROUNDS SEED DIR      a child process changes a table in random transactions and is killed (SIGKILL) at a random
//                                          moment; the table must then be exactly the last commit the child finished, or the one it
//                                          was making when it died
//        ctcrash power ROUNDS SEED DIR     the same with a simulated power loss: the file the next process opens is what had been
//                                          flushed to disk (fdatasync) plus, for every 512-byte sector written since, at random the
//                                          new or the old bytes, and at random the old or the new file length
//        ctcrash readers SECONDS SEED DIR  reader processes take snapshots and search while a writer commits and merges; every
//                                          snapshot must keep its rows while it lives and must be a state the writer committed
// After each crash the parent opens the table, checks it, and changes it in transactions of its own (so the allocator's free
// lists, rebuilt from the commit, are used), then closes, opens and checks it again.
#include "ctree.h"
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
using namespace ctree;
using std::string;

static std::mt19937_64 rng;
static size_t pick(size_t n) { return rng() % n; }
static double now() { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }

// Rows (word, number) from a small domain, so that erases find rows and merges come often.
static table::row rand_row() { return {string(1, (char)('a' + pick(20))) + std::to_string(pick(40)), (int64_t)pick(500)}; }
static string key_str(const std::vector<std::string_view> &k) { string s; for (auto x : k) { s += std::to_string(x.size()); s += ':'; s += x; } return s; }
static string rkey(const table::row &r) { auto e = table::encode(r); return key_str(std::vector<std::string_view>(e.begin(), e.end())); }
template <class T> static std::set<string> rows_of(const T &t, long *dups = nullptr) {
  std::set<string> s;
  t.search(expr::all(), [&](const table::row_ref &r) { std::vector<std::string_view> k; for (size_t c = 0; c < r.size(); ++c) k.push_back(r.key(c)); if (!s.insert(key_str(k)).second && dups) ++*dups; });
  return s;
}
static uint64_t digest(const std::set<string> &s) {
  uint64_t h = 1469598103934665603ULL;
  for (const auto &x : s) { for (unsigned char c : x) h = (h ^ c) * 1099511628211ULL; h = (h ^ 0xff) * 1099511628211ULL; }
  return h ^ s.size();
}
static string slurp(const string &f) { string s; FILE *p = fopen(f.c_str(), "rb"); if (!p) return s; char b[1 << 16]; size_t n; while ((n = fread(b, 1, sizeof b, p)) > 0) s.append(b, n); fclose(p); return s; }
static void spit(const string &f, const string &s) { FILE *p = fopen(f.c_str(), "wb"); fwrite(s.data(), 1, s.size(), p); fflush(p); fsync(fileno(p)); fclose(p); }
static void rm_table(const string &f) { remove(f.c_str()); remove((f + "-readers").c_str()); }

// ---- the child: random transactions, reported to the parent through a pipe
struct msg { char type; uint64_t d; }; // 'P': about to commit a state with digest d; 'C': committed it
static int OUT = -1;
static void say(char t, uint64_t d) { msg m{t, d}; if (write(OUT, &m, sizeof m) != sizeof m) _exit(3); }
static std::function<void()> op_point; // a crash point between changes (power mode)

static void workload(const string &file, durability dur) {
  table t(file, false, dur);
  std::set<string> ref = rows_of(t);
  for (;;) {
    size_t kind = pick(10);
    if (kind < 7) { // a transaction of 1 to 50 changes, sometimes with a merge, sometimes rolled back
      auto tx = t.begin(); std::set<string> work = ref;
      size_t n = 1 + pick(50);
      for (size_t i = 0; i < n; ++i) {
        table::row r = rand_row(); string k = rkey(r);
        if (pick(3)) { t.insert(r); work.insert(k); } else { t.erase(r); work.erase(k); }
        if (op_point) op_point();
      }
      if (pick(6) == 0) t.merge();
      if (pick(5) == 0) tx.rollback();
      else { say('P', digest(work)); tx.commit(); ref = work; say('C', digest(ref)); }
    } else if (kind < 9) { // one change, a transaction of its own
      table::row r = rand_row(); string k = rkey(r); std::set<string> work = ref;
      bool ins = pick(3); if (ins) work.insert(k); else work.erase(k);
      say('P', digest(work)); if (ins) t.insert(r); else t.erase(r); ref = work; say('C', digest(ref));
    } else { // a bulk load
      std::vector<table::erow> rows; std::set<string> work = ref;
      for (int i = 0; i < 30; ++i) { table::row r = rand_row(); work.insert(rkey(r)); rows.push_back(table::encode(r)); }
      say('P', digest(work)); t.bulk_load(rows); ref = work; say('C', digest(ref));
    }
    if (op_point) op_point();
  }
}

// ---- power mode: what a power loss would leave
static string synced;   // the file as of the last flush
static string the_file, the_img; // the table's path in the child, and where the crash image goes
static void crash_image() {
  const string &img = the_img;
  string cur = slurp(the_file);
  size_t len = cur.size() > synced.size() && pick(2) ? cur.size() : synced.size();
  if (len > cur.size()) len = cur.size(); // a file never shrinks here
  string out(len, '\0');
  for (size_t at = 0; at < len; at += 512) {
    size_t n = std::min<size_t>(512, len - at);
    bool in_old = at + n <= synced.size(), same = in_old && !memcmp(synced.data() + at, cur.data() + at, n);
    if (same) memcpy(&out[at], cur.data() + at, n);
    else if (pick(2)) memcpy(&out[at], cur.data() + at, n);                 // the new bytes reached the disk
    else if (in_old) memcpy(&out[at], synced.data() + at, n);               // they did not: the old bytes
    // else: beyond the old end and not written: zeros
  }
  spit(img, out);
  _exit(0);
}

// The parent's side of a crash: check the table against what the child reported, then change it in transactions of its own.
static long checked = 0, as_committed = 0, as_pending = 0, bad = 0;
static bool after_crash(const string &file, const std::vector<msg> &ms, uint64_t &state) {
  uint64_t lastC = state, P = 0; bool hasP = false;
  for (const auto &m : ms) { if (m.type == 'C') { lastC = m.d; hasP = false; } else { P = m.d; hasP = true; } }
  std::set<string> rows; long dups = 0;
  try {
    table t(file);
    rows = rows_of(t, &dups);
    uint64_t d = digest(rows); ++checked;
    if (dups || t.size() != rows.size()) { ++bad; printf("  %ld duplicate rows, size %zu, %zu rows\n", dups, t.size(), rows.size()); return false; }
    if (d == lastC) ++as_committed;
    else if (hasP && d == P) ++as_pending;
    else { ++bad; printf("  the table (%zu rows) is neither the last commit nor the one under way\n", rows.size()); return false; }
    // Transactions of our own on the recovered table, then close, open and check.
    for (int i = 0; i < 5; ++i) {
      auto tx = t.begin();
      for (int j = 0; j < 40; ++j) { table::row r = rand_row(); string k = rkey(r); if (pick(3)) { t.insert(r); rows.insert(k); } else { t.erase(r); rows.erase(k); } }
      if (pick(2)) t.merge();
      tx.commit();
    }
  } catch (const std::exception &e) { ++bad; printf("  opening after the crash: %s\n", e.what()); return false; }
  try {
    table t(file);
    std::set<string> got = rows_of(t);
    if (got != rows) { ++bad; printf("  after our own transactions: %zu rows, want %zu\n", got.size(), rows.size()); return false; }
    state = digest(rows);
  } catch (const std::exception &e) { ++bad; printf("  reopening: %s\n", e.what()); return false; }
  return true;
}

static std::vector<msg> drain(int fd) {
  std::vector<msg> ms; msg m; ssize_t n;
  while ((n = read(fd, &m, sizeof m)) == sizeof m) ms.push_back(m);
  return ms;
}

int main(int c, char **v) {
  if (c < 5) { fprintf(stderr, "usage: ctcrash kill|power ROUNDS SEED DIR | readers SECONDS SEED DIR\n"); return 2; }
  string mode = v[1]; long rounds = atol(v[2]); uint64_t seed = strtoull(v[3], nullptr, 10); string dir = v[4];
  rng.seed(seed);
  if (mode == "kill" || mode == "power") {
    string file = dir + "/" + mode + ".ctree", img = dir + "/" + mode + ".img";
    rm_table(file); rm_table(img);
    { table t(file); } // made before the first crash: a crash while a new file is being made is not covered
    uint64_t state = digest({});
    long flush_crashes = 0, op_crashes = 0;
    for (long round = 0; round < rounds; ++round) {
      int fd[2]; if (pipe(fd)) return 3;
      uint64_t cs = seed * 1000003 + round;
      durability dur = mode == "power" || round % 2 ? durability::full : durability::process;
      bool at_flush = pick(2); long countdown = 1 + pick(mode == "power" ? 80 : 1); bool before = pick(2);
      if (mode == "power") ++(at_flush ? flush_crashes : op_crashes);
      pid_t pid = fork();
      if (pid == 0) {
        close(fd[0]); OUT = fd[1]; rng.seed(cs);
        if (mode == "power") {
          the_file = file; the_img = img; synced = slurp(file);
          auto point = [&](bool flush) {
            if (flush && at_flush && before && --countdown == 0) crash_image(); // the flush did not complete
            if (flush) synced = slurp(file);                                            // every flush is recorded
            if (flush && at_flush && !before && --countdown == 0) crash_image(); // it did, and the power went right after
          };
          detail::sync_hook = [point](const string &) { point(true); };
          if (!at_flush) { long n = 1 + pick(400); op_point = [n]() mutable { if (--n == 0) crash_image(); }; }
        }
        try { workload(file, dur); } catch (const std::exception &e) { fprintf(stderr, "child: %s\n", e.what()); _exit(4); }
        _exit(0);
      }
      close(fd[1]);
      int st = 0;
      if (mode == "kill") { struct timespec ts{0, (long)(1 + pick(60)) * 1000000L}; nanosleep(&ts, nullptr); kill(pid, SIGKILL); }
      waitpid(pid, &st, 0);
      std::vector<msg> ms = drain(fd[0]); close(fd[0]);
      if (mode == "kill" && !(WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL)) { ++bad; printf("round %ld: the child ended by itself (status %d)\n", round, st); }
      if (mode == "power" && !(WIFEXITED(st) && WEXITSTATUS(st) == 0)) { ++bad; printf("round %ld: the child failed (status %d)\n", round, st); continue; }
      string check = mode == "power" ? img : file;
      if (!after_crash(check, ms, state)) printf("round %ld (%zu messages, %s)\n", round, ms.size(), mode == "power" ? (at_flush ? (before ? "at a flush, before it" : "at a flush, after it") : "between changes") : (dur == durability::full ? "full" : "process"));
      if (mode == "power") { rm_table(file); if (rename(img.c_str(), file.c_str())) return 3; remove((img + "-readers").c_str()); }
    }
    struct stat sb; stat(file.c_str(), &sb);
    printf("%s: %ld rounds, %ld tables checked: %ld as the last commit, %ld as the commit under way; %ld wrong", mode.c_str(), rounds, checked, as_committed, as_pending, bad);
    if (mode == "power") printf(" (%ld crashes at a flush, %ld between changes)", flush_crashes, op_crashes);
    printf("; file %.1f MB\n", sb.st_size / 1e6);
    rm_table(file);
    return bad != 0;
  }
  if (mode == "readers") {
    string file = dir + "/readers.ctree", log = dir + "/readers";
    rm_table(file);
    std::map<uint64_t, uint64_t> committed; // commit -> digest of its rows
    std::set<string> ref;
    {
      table t(file);
      std::vector<table::erow> rows; for (int i = 0; i < 2000; ++i) { table::row r = rand_row(); ref.insert(rkey(r)); rows.push_back(table::encode(r)); }
      t.bulk_load(rows); committed[t.committed()] = digest(ref);
    }
    const int R = 4; double end = now() + rounds; pid_t kids[R];
    for (int k = 0; k < R; ++k) {
      kids[k] = fork();
      if (kids[k] == 0) {
        rng.seed(seed * 7919 + k); long snaps = 0, wrong = 0, searches = 0;
        try {
          table t(file, k % 2 == 1); // two read-only handles, two writable ones that only read
          FILE *out = fopen((log + std::to_string(k) + ".txt").c_str(), "w");
          while (now() < end) {
            auto s = t.snap(); long dups = 0;
            std::set<string> a = rows_of(s, &dups);
            if (dups || a.size() != s.size()) ++wrong;
            struct timespec ts{0, (long)(1 + pick(5)) * 1000000L}; nanosleep(&ts, nullptr);
            if (rows_of(s) != a) ++wrong; // the snapshot still holds its rows after the writer has moved on
            fprintf(out, "%lu %lu\n", (unsigned long)s.seq(), (unsigned long)digest(a)); ++snaps;
            long d2 = 0; rows_of(t, &d2); ++searches; if (d2) ++wrong; // a search of the newest commit
          }
          fprintf(out, "end %ld %ld %ld\n", snaps, searches, wrong); fclose(out);
        } catch (const std::exception &e) { fprintf(stderr, "reader %d: %s\n", k, e.what()); _exit(4); }
        _exit(0);
      }
    }
    long txs = 0, merges = 0;
    {
      table t(file);
      while (now() < end) {
        auto tx = t.begin();
        for (int j = 0; j < 50; ++j) { table::row r = rand_row(); string k = rkey(r); if (pick(3)) { t.insert(r); ref.insert(k); } else { t.erase(r); ref.erase(k); } }
        if (pick(3) == 0) { t.merge(); ++merges; }
        tx.commit(); ++txs; committed[t.committed()] = digest(ref);
      }
    }
    long snaps = 0, searches = 0, wrong = 0, unknown = 0;
    for (int k = 0; k < R; ++k) {
      int st; waitpid(kids[k], &st, 0); if (!(WIFEXITED(st) && WEXITSTATUS(st) == 0)) { ++bad; printf("reader %d failed (status %d)\n", k, st); }
      FILE *in = fopen((log + std::to_string(k) + ".txt").c_str(), "r"); if (!in) { ++bad; continue; }
      char line[128];
      while (fgets(line, sizeof line, in)) {
        unsigned long a, b; long x, y, z;
        if (sscanf(line, "end %ld %ld %ld", &x, &y, &z) == 3) { snaps += x; searches += y; wrong += z; continue; }
        if (sscanf(line, "%lu %lu", &a, &b) == 2) { auto it = committed.find(a); if (it == committed.end() || it->second != b) ++unknown; }
      }
      fclose(in); remove((log + std::to_string(k) + ".txt").c_str());
    }
    struct stat sb; stat(file.c_str(), &sb); double mb1 = sb.st_size / 1e6;
    uint64_t waiting_before = 0, waiting_after = 0;
    { table t(file); waiting_before = t.waiting(); for (int i = 0; i < 3; ++i) { t.merge(); auto tx = t.begin(); t.insert(rand_row()); tx.commit(); } t.merge(); waiting_after = t.waiting(); }
    stat(file.c_str(), &sb);
    printf("readers: %ld commits (%ld with a merge) while %d readers took %ld snapshots and %ld searches; %ld snapshots changed or held duplicates, %ld were not a committed state; file %.1f MB (%.1f MB after the readers left); blocks kept for readers: %lu at the end, %lu once they had left\n",
           txs, merges, R, snaps, searches, wrong, unknown, mb1, sb.st_size / 1e6, (unsigned long)waiting_before, (unsigned long)waiting_after);
    if (waiting_after > 2) { ++bad; printf("  blocks are still kept with no reader left\n"); }
    bad += wrong + unknown;
    rm_table(file);
    return bad != 0;
  }
  fprintf(stderr, "unknown mode %s\n", mode.c_str()); return 2;
}
