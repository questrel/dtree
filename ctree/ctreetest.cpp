// ctreetest: ctree against a brute-force reference. The reference works on the values themselves (numbers as long double, which
// holds every int64 and double exactly on x86-64; text as bytes) with three-valued logic, and keeps the rows in a std::map, so it
// shares nothing with ctree's keys, normal form or planner.
// usage: ctreetest [ROUNDS] [SEED] [DIR] [file [process]]   with "file", the table lives in DIR/ctreetest.ctree (shared_memory_allocator) and is
// closed and opened again (sometimes read-only) between rounds; otherwise it is in memory
#include "ctree.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <set>
using namespace ctree;
using std::string;

static std::mt19937_64 rng;
static size_t pick(size_t n) { return rng() % n; }

static value norm(value v) { // the reference's canonical form: -0 is 0, an integral double within int64 is an int
  if (v.index() == 2) { double d = std::get<2>(v); if (d == 0) d = 0;
    if (d >= -9223372036854775808.0 && d < 9223372036854775808.0 && d == std::trunc(d)) return (int64_t)d; return d; }
  return v;
}
static string repr(const value &v0) {
  value v = norm(v0); char b[64];
  switch (v.index()) {
  case 0: return "n";
  case 1: snprintf(b, sizeof b, "i%lld", (long long)std::get<1>(v)); return b;
  case 2: snprintf(b, sizeof b, "d%a", std::get<2>(v)); return b;
  default: { string s = "t"; for (unsigned char c : std::get<3>(v)) { snprintf(b, sizeof b, "%02x", c); s += b; } return s; }
  }
}
static table::row trim(table::row r) { while (!r.empty() && r.back().index() == 0) r.pop_back(); return r; }
static string rrepr(const table::row &r0) { string s; for (const auto &v : trim(r0)) s += repr(v) + "|"; return s; }

static value rand_value() {
  static const std::vector<value> pool = {
    null, (int64_t)-3, (int64_t)-1, (int64_t)0, (int64_t)1, (int64_t)2, (int64_t)3, (int64_t)((1LL << 53) + 1), (int64_t)(1LL << 60),
    (int64_t)((1LL << 60) + 1), (int64_t)(-(1LL << 60) - 1), std::numeric_limits<int64_t>::max(), std::numeric_limits<int64_t>::min(),
    -2.5, 0.5, 2.0, 3.0, -0.0, 1e300, -1e300, (double)(1LL << 60), 9223372036854775808.0, 2.75,
    (int64_t)12345, (int64_t)((1LL << 53) - 1), (int64_t)(-(1LL << 53) - 1), (int64_t)(-(1LL << 53) - 3), (int64_t)((1LL << 62) + 3),
    std::numeric_limits<int64_t>::min() + 1, std::numeric_limits<int64_t>::max() - 1, 1e-300, -1e-300, 5e-324, 0.1, -0.1, 12345.0,
    (double)(1LL << 53), -9223372036854775808.0, 4.9e-324 * 3, 1.0 / 0.0, -1.0 / 0.0,
    string(""), string("a"), string("ab"), string("abc"), string("b"), string("\xff"), string("a\xff"), string("\xff\xff"), string("ba"),
    string("\0a", 2), string("a\0", 2), string(300, 'q'), string(200, 'z') }; // long keys: rows in the long form
  return pool[pick(pool.size())];
}
static table::row rand_row() { table::row r(pick(5)); for (auto &v : r) v = rand_value(); return r; }

// ---- the reference query: a tree of comparisons, kept apart from ctree::expr so the reference evaluates it itself
struct rq { int kind; size_t col; op o; value v; std::vector<rq> sub; }; // kind 0 cmp, 1 and, 2 or, 3 not, 4 true
static rq rand_q(int depth) {
  int k = depth > 2 ? 0 : (int)pick(depth == 0 ? 4 : 5);
  if (k == 4 && pick(3)) k = 0;
  rq q{k, pick(5), (op)pick(7), rand_value(), {}};
  if (q.o == op::starts_with && q.v.index() != 3) q.v = string(pick(2) ? "a" : "\xff");
  if (k == 1 || k == 2) { size_t n = 2 + pick(2); for (size_t i = 0; i < n; ++i) q.sub.push_back(rand_q(depth + 1)); }
  if (k == 3) q.sub.push_back(rand_q(depth + 1));
  return q;
}
static expr to_expr(const rq &q) {
  switch (q.kind) {
  case 0: return expr::cmp(q.col, q.o, q.v);
  case 1: { expr e = to_expr(q.sub[0]); for (size_t i = 1; i < q.sub.size(); ++i) e = e && to_expr(q.sub[i]); return e; }
  case 2: { expr e = to_expr(q.sub[0]); for (size_t i = 1; i < q.sub.size(); ++i) e = e || to_expr(q.sub[i]); return e; }
  case 3: return !to_expr(q.sub[0]);
  default: return expr::all();
  }
}
enum tv { F, U, T };
static tv ref_cmp(const value &a0, op o, const value &b0) {
  value a = norm(a0), b = norm(b0);
  if (a.index() == 0 || b.index() == 0) return U;
  bool an = a.index() != 3, bn = b.index() != 3;
  if (an != bn) return U;
  int c;
  if (an) {
    long double x = a.index() == 1 ? (long double)std::get<1>(a) : (long double)std::get<2>(a);
    long double y = b.index() == 1 ? (long double)std::get<1>(b) : (long double)std::get<2>(b);
    c = x < y ? -1 : x > y;
  } else {
    const string &x = std::get<3>(a), &y = std::get<3>(b);
    if (o == op::starts_with) return x.compare(0, y.size(), y) == 0 && x.size() >= y.size() ? T : F;
    int k = x.compare(y); c = k < 0 ? -1 : k > 0;
  }
  bool r = false;
  switch (o) {
  case op::eq: r = c == 0; break; case op::ne: r = c != 0; break; case op::lt: r = c < 0; break; case op::le: r = c <= 0; break;
  case op::gt: r = c > 0; break; case op::ge: r = c >= 0; break; case op::starts_with: return U; // a number never starts with text
  }
  return r ? T : F;
}
static tv ref_eval(const rq &q, const table::row &r) {
  switch (q.kind) {
  case 0: return ref_cmp(q.col < r.size() ? r[q.col] : null, q.o, q.v);
  case 1: { tv x = T; for (const auto &s : q.sub) x = std::min(x, ref_eval(s, r)); return x; }
  case 2: { tv x = F; for (const auto &s : q.sub) x = std::max(x, ref_eval(s, r)); return x; }
  case 3: { tv x = ref_eval(q.sub[0], r); return x == T ? F : x == F ? T : U; }
  default: return T;
  }
}

static bool ro_open(table &t) { try { t.merge(); return false; } catch (const std::runtime_error &) { return true; } }

int main(int c, char **v) {
  int rounds = c > 1 ? atoi(v[1]) : 200; rng.seed(c > 2 ? strtoull(v[2], nullptr, 10) : 1);
  string dir = c > 3 ? v[3] : ".", file = dir + "/ctreetest.ctree";
  long bad = 0, queries = 0, exact = 0, scans = 0;
  // 1. keys: order and round trip
  for (int i = 0; i < 200000; ++i) {
    value a = rand_value(), b = rand_value();
    if (repr(value_of(key_of(a))) != repr(a)) { if (bad++ < 10) printf("round trip %s -> %s\n", repr(a).c_str(), repr(value_of(key_of(a))).c_str()); }
    int k = std::string_view(key_of(a)).compare(key_of(b)); k = k < 0 ? -1 : k > 0;
    int kind_a = a.index() == 0 ? 0 : a.index() == 3 ? 2 : 1, kind_b = b.index() == 0 ? 0 : b.index() == 3 ? 2 : 1;
    int want = kind_a != kind_b ? (kind_a < kind_b ? -1 : 1) : kind_a == 0 ? 0 : ref_cmp(a, op::lt, b) == T ? -1 : ref_cmp(a, op::eq, b) == T ? 0 : 1;
    if (k != want && bad++ < 10) printf("order %s vs %s: keys %d, values %d\n", repr(a).c_str(), repr(b).c_str(), k, want);
  }
  // 1b. random numbers of every size, ints against doubles, and how long the keys are
  { long kb = 0; size_t len[12] = {};
    auto rnum = [&]() -> value {
      uint64_t r = rng(); int s = pick(64);
      if (pick(2)) { int64_t x = (int64_t)(r >> s); return pick(2) ? x : -x; }
      double d; memcpy(&d, &r, 8); if (d != d) d = (double)(int64_t)r; return d;
    };
    for (int i = 0; i < 1000000; ++i) {
      value a = rnum(), b = pick(4) ? rnum() : (a.index() == 1 ? value((double)std::get<1>(a)) : a.index() == 2 && std::get<2>(a) > -9e18 && std::get<2>(a) < 9e18 ? value((int64_t)std::get<2>(a)) : rnum());
      std::string ka = key_of(a), kb2 = key_of(b); ++len[ka.size()];
      if (repr(value_of(ka)) != repr(norm(a))) { if (kb++ < 10) printf("round trip %s -> %s\n", repr(a).c_str(), repr(value_of(ka)).c_str()); }
      int k = std::string_view(ka).compare(kb2); k = k < 0 ? -1 : k > 0;
      int want = ref_cmp(a, op::lt, b) == T ? -1 : ref_cmp(a, op::eq, b) == T ? 0 : 1;
      if (k != want && kb++ < 10) printf("order %s vs %s: keys %d, values %d\n", repr(a).c_str(), repr(b).c_str(), k, want);
    }
    printf("random numbers: %ld wrong; key lengths", kb); for (int i = 2; i < 12; ++i) printf(" %d:%zu", i, len[i]); printf("\n"); bad += kb; }
  printf("keys: %ld wrong\n", bad);
  // 2. tables
  bool in_file = c > 4 && string(v[4]) == "file"; remove(file.c_str()); remove((file + "-readers").c_str());
  durability dur = c > 5 && string(v[5]) == "process" ? durability::process : durability::full;
  std::unique_ptr<table> t(in_file ? new table(file, false, dur) : new table()); std::map<string, table::row> ref; long reopened = 0, ro = 0;
  long txs = 0, rolled = 0, snaps = 0, snapq = 0;
  // A query checked against a reference: the table's search, count and explain, or a snapshot's.
  auto check = [&](auto &src, const std::map<string, table::row> &r0, int round, int qi) {
    rq q = rand_q(0); expr e = to_expr(q); ++queries;
    std::set<string> want, got; long dups = 0;
    for (const auto &[k, r] : r0) if (ref_eval(q, r) == T) want.insert(k);
    src.search(e, [&](const table::row_ref &r) {
      if (!got.insert(rrepr(r.values())).second) ++dups;
      for (size_t c = 0; c < r.size(); ++c) { value x = norm(r[c]); int64_t want_i = x.index() == 1 ? std::get<1>(x) : -77; if (r.integer(c, -77) != want_i) ++dups; } });
    size_t n = src.count(e);
    string how = src.explain(e); exact += how.find("exact") != string::npos; scans += how.find("full") != string::npos;
    if ((want != got || dups || n != want.size()) && bad++ < 10) {
      printf("round %d query %d: want %zu got %zu dups %ld count %zu (%s)\n", round, qi, want.size(), got.size(), dups, n, how.c_str());
      for (auto &k : want) if (!got.count(k)) printf("  missing %s\n", k.c_str());
      for (auto &k : got) if (!want.count(k)) printf("  extra %s\n", k.c_str());
    }
  };
  for (int round = 0; round < rounds; ++round) {
    if (in_file && ro_open(*t)) { t.reset(); t.reset(new table(file, false, dur)); } // close first: one mapping of the file at a time
    // Sometimes a snapshot first: whatever happens in this round, it must still show the table as it is now.
    std::unique_ptr<table::snapshot> snap; std::map<string, table::row> snap_ref;
    if (pick(4) == 0) { snap.reset(new table::snapshot(t->snap())); snap_ref = ref; ++snaps; }
    // Sometimes the round's changes are one transaction, committed or rolled back.
    std::unique_ptr<table::transaction> tx; std::map<string, table::row> before;
    if (pick(3) == 0) { tx.reset(new table::transaction(t->begin())); before = ref; ++txs; }
    size_t ops = 1 + pick(300);
    for (size_t i = 0; i < ops; ++i) {
      table::row r = rand_row(); string k = rrepr(r);
      if (pick(4)) { bool did = t->insert(r); if (did != !ref.count(k) && bad++ < 10) printf("insert %s said %d\n", k.c_str(), did); ref.emplace(k, trim(r)); }
      else { bool did = t->erase(r); if (did != (ref.count(k) > 0) && bad++ < 10) printf("erase %s said %d\n", k.c_str(), did); ref.erase(k); }
    }
    if (tx) {
      if (pick(5) == 0) t->merge(); // a merge inside the transaction
      if (t->size() != ref.size() && bad++ < 10) printf("round %d: size %zu in the transaction, reference %zu\n", round, t->size(), ref.size());
      if (pick(3) == 0) { tx->rollback(); ref = before; ++rolled; } else tx->commit();
      tx.reset();
    }
    if (snap) {
      if (snap->size() != snap_ref.size() && bad++ < 10) printf("round %d: snapshot size %zu, reference %zu\n", round, snap->size(), snap_ref.size());
      for (int qi = 0; qi < 20; ++qi) { check(*snap, snap_ref, round, -1 - qi); ++snapq; }
    }
    switch (pick(6)) {
    case 0: t->merge(); break;
    case 1: if (in_file) { snap.reset(); t.reset(); ++reopened; if (pick(3) == 0) { ++ro; t.reset(new table(file, true)); } else t.reset(new table(file, false, dur)); } break;
    case 2: { std::vector<table::erow> rows; for (int i = 0; i < 50; ++i) { table::row r = rand_row(); ref.emplace(rrepr(r), trim(r)); rows.push_back(table::encode(r)); }
      t->bulk_load(rows); break; }
    default: break;
    }
    if (t->size() != ref.size() && bad++ < 10) printf("round %d: size %zu, reference %zu\n", round, t->size(), ref.size());
    for (int qi = 0; qi < 100; ++qi) check(*t, ref, round, qi);
    if (snap) { // the snapshot outlived the round's queries and the change of table state; it still shows the old rows
      for (int qi = 0; qi < 5; ++qi) { check(*snap, snap_ref, round, -100 - qi); ++snapq; }
      snap.reset();
    }
  }
  printf("%s, reopened %ld times (%ld read-only); %ld transactions (%ld rolled back), %ld snapshots (%ld queries)\n", in_file ? "in a file" : "in memory", reopened, ro, txs, rolled, snaps, snapq);
  printf("tables: %d rounds, %ld queries (%ld exact plans, %ld full scans), %zu rows at the end, %ld wrong\n", rounds, queries, exact, scans, t->size(), bad);
  t.reset(); remove(file.c_str()); remove((file + "-readers").c_str());
  return bad != 0;
}
