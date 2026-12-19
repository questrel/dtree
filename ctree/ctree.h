// ctree ("Claude tree"): a table of rows with every column indexed, meant to do what Dean Inada's dtree (qtl::store) does at the
// speed of a plain sorted index. Chris, 18 Dec 2026: "if you have a design that would meet or exceed the power of dtree but achieve
// the speed of our index, create a c++ class to implement it"; "call it ctree for 'claude tree'".
//
// What it holds
//   A set of rows (duplicates are kept once, as dtree's searches return them). A row is a vector of values of any length; a value is
//   null, a number (int64 or double, compared as exact mathematical values, so 3 == 3.0 and 2^62+1 > 2^62) or text (bytes). A missing
//   column is null, and trailing nulls are dropped, so {a} and {a, null} are the same row.
//
// What it answers
//   Any boolean query over the columns: comparisons (==, !=, <, <=, >, >=, starts_with) combined with AND, OR and NOT. Comparisons use
//   three-valued logic as SQL and dtree do: comparing null, or a value of the other kind (a number with text), is unknown, NOT of
//   unknown is unknown, and only rows for which the query is true are returned. A search hands each row to a callback; count() counts.
//
// How it is fast
//   1. The rows sit in one sorted run, in lexicographic order of their columns, in a flat buffer with no pointers. A condition on
//      column 0, or equalities on columns 0..k-1 with a condition on column k, is two binary searches, and the answer is a contiguous
//      stretch of rows, exactly the layout of our search's inverted index.
//   2. Every other column has its own sorted list of row numbers (by that column's value), so a condition on any column is also two
//      binary searches. dtree prunes only along the columns it has split on.
//   3. A query is first rewritten so that NOT and != disappear: every comparison becomes a range of one column inside one kind of
//      value (numbers or text), and NOT is pushed down by De Morgan, which is exact under three-valued logic. In an AND, ranges on the
//      same column are intersected. The planner then picks the cheapest way in: the leading-column prefix, one column's range or the
//      union of an OR's ranges, using exact counts from the binary searches. When that way in is the whole query, the rows it gives
//      need no test at all; otherwise each candidate row is tested once with the whole query.
//   4. Values are stored as order-preserving byte keys, so every comparison is a memcmp.
//   5. Changes are appended to a change buffer (an insert or an erase record) that searches read too; when it passes max(4096, rows/16)
//      records it is merged into a new sorted run with new column lists (amortized O(log n) per change).
//   6. A table can live in a file, through questrel::shared_memory_allocator: all its blocks are allocated in the file, which is
//      mapped at the same address every time, so opening a table is one mmap per block, with nothing read, parsed or rebuilt.
//
// Transactions (19 Dec 2026, Chris: "survive both types of crashes", readers in other processes, "implement it on the ctree branch")
//   begin() opens a write transaction: changes go into it, the handle's searches see them, and commit() makes them the table's state
//   at once, or rollback() drops them. A change made outside a transaction is a transaction of its own. Nothing a commit points to is
//   ever changed: the run is written whole, the buffer only appended to, and a commit is one of two checksummed commit records, written
//   alternately after the data has reached the disk (durability::full: fdatasync before and after it). A crash of the process, or a
//   power loss, leaves the last commit whose record is whole, and the next write transaction rebuilds the allocator's free lists from
//   it, so blocks a crashed transaction had taken come back. One write transaction at a time per file (the allocator's file lock).
//   Readers, in any number of processes, read the newest commit or a snapshot() fixed at one commit, without locks: a block a newer
//   commit no longer uses is freed only when no reader's slot (PATH-readers, one per handle, held by a lock the kernel drops when a
//   process dies) shows an older commit.
// Threads: any number of concurrent searches on one handle, or one writer alone (as with a std::container).
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <set>
#include <type_traits>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <variant>
#include <new>
#include "shared_memory_allocator.h" // questrel::shared_memory_allocator, the corrected copy (Drive Unix/local/include)
#include <vector>

namespace ctree {

// ---------------------------------------------------------------- values and their byte keys
struct null_t { bool operator==(const null_t &) const { return true; } };
using value = std::variant<null_t, int64_t, double, std::string>;
inline const value null{};

// A key is the value's bytes in an order that memcmp (std::string_view::compare) gets right: the empty key is null, then all
// numbers (tag 0x20), then all text (tag 0x40). Text is 0x40 followed by its bytes. A number is 0x20, then D, the largest double
// not above it, with its sign flipped for byte order (big-endian) and its trailing zero bytes dropped, so small whole numbers and
// short fractions take 1 to 4 bytes (12345 is 20 c0 c8 1c 80). An int64 that no double holds exactly (beyond 2^53) adds what is
// left over, 1 to 2047, as 2 bytes after the whole 8 bytes of D. Dropping trailing zeros keeps the order: of two keys that first
// differ where one has run out, the shorter had zeros there. And since D is never above the number, the remainder only ever
// raises it: (D) < (D, r) < the next double. So int64 and double compare as the numbers they are, by memcmp.
enum : unsigned char { TAG_NUM = 0x20, TAG_TEXT = 0x40 };

namespace detail {
inline void put64(std::string &s, uint64_t x) { for (int i = 7; i >= 0; --i) s.push_back((char)(unsigned char)(x >> (8 * i))); }
inline uint64_t get64(const char *p) { uint64_t x; memcpy(&x, p, 8); return __builtin_bswap64(x); }
inline uint64_t flip_double(double d) {
  if (d == 0) d = 0; // -0.0 is 0
  uint64_t b; memcpy(&b, &d, 8);
  return (b >> 63) ? ~b : b | (uint64_t(1) << 63);
}
inline double unflip_double(uint64_t b) { b = (b >> 63) ? b & ~(uint64_t(1) << 63) : ~b; double d; memcpy(&d, &b, 8); return d; }
inline std::string num_key(double d, unsigned rem) {
  uint64_t f = flip_double(d); char b[12]; b[0] = (char)TAG_NUM;
  for (int i = 0; i < 8; ++i) b[1 + i] = (char)(unsigned char)(f >> (56 - 8 * i));
  if (rem) { b[9] = (char)(rem >> 8); b[10] = (char)rem; return std::string(b, 11); }
  size_t n = 9; while (n > 1 && b[n - 1] == 0) --n; // never all zero: that would be a NaN
  return std::string(b, n);
}
// A number key back: D and the remainder. False if the key is not a number.
inline bool num_parts(std::string_view k, double &d, unsigned &rem) {
  if (k.size() < 2 || (unsigned char)k[0] != TAG_NUM) return false;
  if (k.size() == 11) { d = unflip_double(get64(k.data() + 1)); rem = (unsigned char)k[9] << 8 | (unsigned char)k[10]; return true; }
  if (k.size() > 9) return false;
  char b[8] = {}; memcpy(b, k.data() + 1, k.size() - 1);
  d = unflip_double(get64(b)); rem = 0; return true;
}
inline bool int_valued(double d) { return d >= -9223372036854775808.0 && d < 9223372036854775808.0 && d == (double)(int64_t)d; }
} // namespace detail

inline std::string key_of(const value &v) {
  switch (v.index()) {
  case 0: return {};
  case 1: { // the largest double not above i, and what is left over (exact in __int128; under 2^11 for any int64)
    int64_t i = std::get<1>(v); double d = (double)i;
    if ((__int128)d > (__int128)i) d = std::nextafter(d, -INFINITY); // rounded up: take the double below (still integral here)
    return detail::num_key(d, (unsigned)((__int128)i - (__int128)d));
  }
  case 2: {
    double d = std::get<2>(v);
    if (d != d) throw std::invalid_argument("ctree: NaN has no place in the order");
    return detail::num_key(d, 0);
  }
  default: { std::string s(1, (char)TAG_TEXT); s += std::get<3>(v); return s; }
  }
}
// The value back from its key. A number that is a whole number within int64 comes back as int64 (3.0 is 3).
inline value value_of(std::string_view k) {
  if (k.empty()) return null;
  if ((unsigned char)k[0] == TAG_TEXT) return std::string(k.substr(1));
  double d = 0; unsigned rem = 0; detail::num_parts(k, d, rem);
  if (rem) return (int64_t)((__int128)d + rem); // an integer beyond 2^53: d is integral, below 2^63
  if (detail::int_valued(d)) return (int64_t)d;
  return d;
}
// Keys bounding a kind of value: [kind_lo, kind_hi) holds every key of that kind.
inline std::string kind_lo(unsigned char tag) { return std::string(1, (char)tag); }
inline std::string kind_hi(unsigned char tag) { return std::string(1, (char)(tag + 1)); }

// ---------------------------------------------------------------- queries
enum class op { eq, ne, lt, le, gt, ge, starts_with };

class expr {
public:
  enum kind_t { TRUE_, FALSE_, CMP, AND, OR, NOT, RANGE, UNKNOWN }; // UNKNOWN: a comparison with null, unknown for every row
  kind_t kind = TRUE_;
  size_t col = 0;
  op o = op::eq;
  std::string key;               // CMP: the literal's key
  // RANGE (made by normalize): lo..hi on column col, both inside one kind of value
  std::string lo, hi; bool lo_in = true, hi_in = false; unsigned char tag = 0;
  std::vector<expr> sub;

  static expr all() { return expr{}; }
  static expr none() { expr e; e.kind = FALSE_; return e; }
  static expr cmp(size_t c, op o, const value &v) {
    if (v.index() == 0) { expr e; e.kind = UNKNOWN; return e; } // a comparison with null is unknown, and so is its negation
    expr e; e.kind = CMP; e.col = c; e.o = o; e.key = key_of(v);
    if (o == op::starts_with && v.index() != 3) throw std::invalid_argument("ctree: starts_with needs text");
    return e;
  }
  friend expr operator&&(expr a, expr b) { expr e; e.kind = AND; e.sub.push_back(std::move(a)); e.sub.push_back(std::move(b)); return e; }
  friend expr operator||(expr a, expr b) { expr e; e.kind = OR; e.sub.push_back(std::move(a)); e.sub.push_back(std::move(b)); return e; }
  friend expr operator!(expr a) { expr e; e.kind = NOT; e.sub.push_back(std::move(a)); return e; }
};
// col(2) < 5, col(0) == "word", starts_with(col(0), "pre")
struct col {
  size_t c;
  explicit col(size_t c) : c(c) {}
  template <class T> static value v(const T &x) {
    if constexpr (std::is_same_v<T, value>) return x;
    else if constexpr (std::is_same_v<T, null_t>) return null;
    else if constexpr (std::is_floating_point_v<T>) return (double)x;
    else if constexpr (std::is_integral_v<T>) return (int64_t)x;
    else return std::string(x);
  }
  template <class T> expr operator==(const T &x) const { return expr::cmp(c, op::eq, v(x)); }
  template <class T> expr operator!=(const T &x) const { return expr::cmp(c, op::ne, v(x)); }
  template <class T> expr operator<(const T &x) const { return expr::cmp(c, op::lt, v(x)); }
  template <class T> expr operator<=(const T &x) const { return expr::cmp(c, op::le, v(x)); }
  template <class T> expr operator>(const T &x) const { return expr::cmp(c, op::gt, v(x)); }
  template <class T> expr operator>=(const T &x) const { return expr::cmp(c, op::ge, v(x)); }
};
inline expr starts_with(col c, std::string_view p) { return expr::cmp(c.c, op::starts_with, std::string(p)); }

namespace detail {
// The least key greater than every key that starts with p (p is a text key), or the end of text.
inline std::string prefix_end(std::string p) {
  while (p.size() > 1 && (unsigned char)p.back() == 0xff) p.pop_back();
  if (p.size() <= 1) return kind_hi(TAG_TEXT);
  p.back() = (char)((unsigned char)p.back() + 1); return p;
}
inline expr range(size_t c, unsigned char tag, std::string lo, bool lo_in, std::string hi, bool hi_in) {
  expr e; e.kind = expr::RANGE; e.col = c; e.tag = tag; e.lo = std::move(lo); e.lo_in = lo_in; e.hi = std::move(hi); e.hi_in = hi_in; return e;
}
inline bool range_empty(const expr &r) {
  int k = std::string_view(r.lo).compare(r.hi); return k > 0 || (k == 0 && !(r.lo_in && r.hi_in));
}
// Negation normal form with every comparison turned into ranges. Exact under three-valued logic: a comparison's negation is the
// complement WITHIN its kind of value, so null and the other kind stay unknown both ways, and AND/OR only ever need "true".
inline expr normalize(const expr &e, bool neg) {
  switch (e.kind) {
  case expr::TRUE_: return neg ? expr::none() : expr::all();
  case expr::FALSE_: return neg ? expr::all() : expr::none();
  case expr::UNKNOWN: return expr::none();
  case expr::NOT: return normalize(e.sub.at(0), !neg);
  case expr::AND: case expr::OR: {
    expr r; r.kind = (e.kind == expr::AND) != neg ? expr::AND : expr::OR;
    for (const auto &s : e.sub) {
      expr n = normalize(s, neg);
      if (n.kind == r.kind) { for (auto &x : n.sub) r.sub.push_back(std::move(x)); continue; } // flatten
      r.sub.push_back(std::move(n));
    }
    return r;
  }
  case expr::RANGE: {
    if (!neg) return e;
    expr r; r.kind = expr::OR;
    r.sub.push_back(range(e.col, e.tag, kind_lo(e.tag), true, e.lo, !e.lo_in));
    r.sub.push_back(range(e.col, e.tag, e.hi, !e.hi_in, kind_hi(e.tag), false));
    return r;
  }
  default: break;
  }
  // CMP
  unsigned char tag = (unsigned char)e.key[0]; std::string L = kind_lo(tag), H = kind_hi(tag);
  op o = e.o;
  if (neg) {
    switch (o) {
    case op::eq: o = op::ne; break; case op::ne: o = op::eq; break; case op::lt: o = op::ge; break;
    case op::le: o = op::gt; break; case op::gt: o = op::le; break; case op::ge: o = op::lt; break;
    case op::starts_with: { expr r; r.kind = expr::OR;
      r.sub.push_back(range(e.col, tag, L, true, e.key, false)); r.sub.push_back(range(e.col, tag, prefix_end(e.key), true, H, false)); return r; }
    }
  }
  switch (o) {
  case op::eq: return range(e.col, tag, e.key, true, e.key, true);
  case op::lt: return range(e.col, tag, L, true, e.key, false);
  case op::le: return range(e.col, tag, L, true, e.key, true);
  case op::gt: return range(e.col, tag, e.key, false, H, false);
  case op::ge: return range(e.col, tag, e.key, true, H, false);
  case op::starts_with: return range(e.col, tag, e.key, true, prefix_end(e.key), false);
  case op::ne: default: { expr r; r.kind = expr::OR;
    r.sub.push_back(range(e.col, tag, L, true, e.key, false)); r.sub.push_back(range(e.col, tag, e.key, false, H, false)); return r; }
  }
}
// Simplify a normalized query: drop TRUE from ANDs and FALSE from ORs, intersect an AND's ranges on the same column.
inline expr simplify(expr e) {
  if (e.kind != expr::AND && e.kind != expr::OR) return e.kind == expr::RANGE && range_empty(e) ? expr::none() : e;
  bool is_and = e.kind == expr::AND;
  std::vector<expr> out;
  for (auto &s : e.sub) {
    expr n = simplify(std::move(s));
    if (n.kind == expr::TRUE_) { if (is_and) continue; return expr::all(); }
    if (n.kind == expr::FALSE_) { if (!is_and) continue; return expr::none(); }
    if (n.kind == e.kind) { for (auto &x : n.sub) out.push_back(std::move(x)); continue; }
    if (is_and && n.kind == expr::RANGE) {
      auto it = std::find_if(out.begin(), out.end(), [&](const expr &x) { return x.kind == expr::RANGE && x.col == n.col; });
      if (it != out.end()) {
        if (it->tag != n.tag) return expr::none(); // a value cannot be a number and text at once
        int k = std::string_view(n.lo).compare(it->lo);
        if (k > 0 || (k == 0 && !n.lo_in)) { it->lo = n.lo; it->lo_in = n.lo_in; }
        k = std::string_view(n.hi).compare(it->hi);
        if (k < 0 || (k == 0 && !n.hi_in)) { it->hi = n.hi; it->hi_in = n.hi_in; }
        if (range_empty(*it)) return expr::none();
        continue;
      }
    }
    out.push_back(std::move(n));
  }
  if (out.empty()) return is_and ? expr::all() : expr::none();
  if (out.size() == 1) return std::move(out[0]);
  e.sub = std::move(out); return e;
}
} // namespace detail

// ---------------------------------------------------------------- storage
// A ctree lives in memory, or in a file mapped through questrel::shared_memory_allocator (the allocator dtree uses for its mapped
// file). In a file, every block of the table is allocated by that allocator: the sorted run, the change buffer, the list of blocks
// kept for older readers, and the meta block with the two commit records, kept as the allocator's root. The allocator maps the file
// at the same address in every process, so opening a table is mapping the file and nothing else.
namespace detail {
// One row as stored, in the run and in the insert buffer alike, packed with no padding. Short form, when n < 128 and the keys
// total under 256 bytes: u8 n, u8 end[n] (the ends of the n keys, from the start of the keys), the keys; a posting row (a word and
// a record number) has 3 header bytes. Long form otherwise: u8 0x80, u32 n, u32 end[n], the keys. Either way column c is found in
// one step.
struct row_at {
  const char *p = nullptr;
  bool small() const { return !((unsigned char)*p & 0x80); }
  uint32_t width() const { if (small()) return (unsigned char)*p; uint32_t n; memcpy(&n, p + 1, 4); return n; }
  std::string_view key(size_t c) const {
    if (small()) {
      const unsigned char *q = (const unsigned char *)p; uint32_t n = q[0]; if (c >= n) return {};
      uint32_t b = c ? q[c] : 0; return std::string_view(p + 1 + n + b, q[1 + c] - b);
    }
    uint32_t n; memcpy(&n, p + 1, 4); if (c >= n) return {};
    uint32_t b = 0, e; if (c) memcpy(&b, p + 5 + 4 * (c - 1), 4); memcpy(&e, p + 5 + 4 * c, 4);
    return std::string_view(p + 5 + 4 * (size_t)n + b, e - b);
  }
  size_t bytes() const {
    if (small()) { uint32_t n = (unsigned char)*p; return 1 + n + (n ? (unsigned char)p[n] : 0); }
    uint32_t n, e = 0; memcpy(&n, p + 1, 4); if (n) memcpy(&e, p + 5 + 4 * (n - 1), 4); return 5 + 4 * (size_t)n + e;
  }
  std::string_view whole() const { return std::string_view(p, bytes()); }
};
inline int cmp_rows(row_at a, row_at b) {
  size_t n = std::max(a.width(), b.width());
  for (size_t c = 0; c < n; ++c) { int k = a.key(c).compare(b.key(c)); if (k) return k; }
  return 0;
}
// A row's stored bytes, from its keys (trailing nulls already dropped). One row has one form, so equal rows have equal bytes.
inline std::string row_bytes(const std::vector<std::string> &e) {
  size_t n = e.size(), s = 0; for (const auto &k : e) s += k.size();
  std::string b;
  if (n < 128 && s < 256) {
    b.push_back((char)n); size_t end = 0; for (const auto &k : e) { end += k.size(); b.push_back((char)(unsigned char)end); }
  } else {
    if (n > 0xffffffffu || s > 0xffffffffu) throw std::length_error("ctree: a row over 4 GB");
    b.push_back((char)0x80); uint32_t w = (uint32_t)n; b.append((const char *)&w, 4);
    uint32_t end = 0; for (const auto &k : e) { end += (uint32_t)k.size(); b.append((const char *)&end, 4); }
  }
  for (const auto &k : e) b += k;
  return b;
}

// A test hook: called after every flush of a table file to disk (fdatasync), with the file's path. ctcrash uses it to keep an image of
// what a power loss at that moment would leave.
inline std::function<void(const std::string &)> sync_hook;

// One block, as asked of the allocator.
struct blk { char *p = nullptr; uint64_t bytes = 0; };

// A committed state. Nothing it points to is changed once it is committed: the run is written whole and never touched again, the
// change buffer is only appended to past buf_used, and the list of blocks waiting to be freed is written whole. So a commit is two
// records in the file's meta block, written alternately (seq goes to slot[seq % 2]), and the table is the newer one whose checksum
// holds: a record torn by a crash fails its checksum, and the other one, with everything it points to, is still intact.
struct commit_rec {
  uint64_t seq, epoch;                    // commit number (from 1); epoch: changes whenever the run is replaced
  char *run; uint64_t run_bytes;          // the sorted run, or null
  char *buf; uint64_t buf_cap, buf_used, buf_recs; // the change buffer: records of u32 kind (1 insert, 2 erase), then the row
  char *pend; uint64_t pend_bytes, pend_n; // blocks this state no longer uses, kept while an older reader may need them
  uint64_t check;
};
struct pend_ent { char *p; uint64_t bytes, retired; }; // retired: the first commit that does not use the block
struct meta {
  char magic[8];                          // "CTREE005"
  uint64_t bytes;
  commit_rec slot[2];
};
inline uint64_t checksum(const commit_rec &c) {
  uint64_t w[offsetof(commit_rec, check) / 8]; memcpy(w, &c, sizeof w);
  uint64_t h = 0x63747265652d3035ULL;
  for (uint64_t x : w) { h ^= x; h *= 0x9e3779b97f4a7c15ULL; h ^= h >> 29; }
  return h | 1; // never 0, so a zeroed record is never valid
}

// Where the blocks come from: the heap, or a file mapped through questrel::shared_memory_allocator.
class arena {
  std::unique_ptr<questrel::shared_memory_allocator<char>> a_;
  std::string path_; bool ro_ = false; int fd_ = -1;
  std::vector<char *> known_; // regions known to be mapped in this process
public:
  arena() = default;
  arena(const std::string &path, bool ro) : a_(new questrel::shared_memory_allocator<char>(path.c_str(), ro)), path_(path), ro_(ro) {
    // A second descriptor, for fdatasync and for mapping regions other processes add. It stays open while the table is: closing any
    // descriptor of the file would drop the allocator's lock (a POSIX record lock belongs to the process and the file).
    fd_ = ::open(path.c_str(), ro ? O_RDONLY : O_RDWR);
    if (fd_ < 0) throw std::runtime_error("ctree: cannot open " + path);
  }
  ~arena() { if (a_) a_->close(); if (fd_ >= 0) ::close(fd_); }
  arena(const arena &) = delete; arena &operator=(const arena &) = delete;
  bool mapped() const { return (bool)a_; }
  char *alloc(size_t n) { // not zeroed: a block the allocator reuses keeps its old bytes
    if (a_) return a_->allocate(n);
    return (char *)::operator new(n, std::align_val_t(64));
  }
  void free(char *p, size_t n) { if (!p) return; if (a_) a_->deallocate(p, n); else ::operator delete(p, std::align_val_t(64)); }
  void *root() const { return a_ ? (void *)a_->get_root() : nullptr; }
  void set_root(void *p) { if (a_) a_->set_root((char *)p); }
  void hold() { if (a_) a_->hold(); }       // the allocator's write lock on the whole file: one writer at a time
  void release() { if (a_) a_->release(); }
  void flush() {
    if (!a_ || ro_) return;
    if (fdatasync(fd_)) throw std::runtime_error("ctree: fdatasync failed");
    if (sync_hook) sync_hook(path_);
  }
  // Map the regions another process has added to the file since this one opened it, so that a newer commit can be read. extend: a
  // region the file is too short for (its growth was lost in a crash; nothing committed is in it) is given its bytes, so that the
  // free-list rebuild can write in it.
  void sync(bool extend) {
    if (!a_) return;
    auto *h = a_->get_header(); struct stat st; if (fstat(fd_, &st)) throw std::runtime_error("ctree: fstat failed");
    static const long page = sysconf(_SC_PAGE_SIZE);
    for (int i = 12; i < 64; ++i) {
      char *b = (char *)h->__free_list[i].__base; if (!b) continue;
      uint64_t sz = uint64_t(1) << i; off_t off = h->__file_offset[i];
      if (!off) throw std::runtime_error("ctree: the file has the allocator's old header");
      if (extend && !ro_ && (uint64_t)st.st_size < (uint64_t)off + sz) {
        if (ftruncate(fd_, off + sz)) throw std::runtime_error("ctree: ftruncate failed");
        st.st_size = off + sz;
      }
      if (std::find(known_.begin(), known_.end(), b) != known_.end()) continue;
      if (msync(b, page, MS_ASYNC) == 0) { known_.push_back(b); continue; } // the allocator mapped it
      if ((uint64_t)st.st_size < (uint64_t)off + sz) continue;               // not ours to map: nothing committed is in it
      void *v = mmap(b, sz, PROT_READ | (ro_ ? 0 : PROT_WRITE), (ro_ ? MAP_PRIVATE : MAP_SHARED) | MAP_FIXED_NOREPLACE, fd_, off);
      if (v != b) { if (v != MAP_FAILED) munmap(v, sz); throw std::runtime_error("ctree: cannot map a region of the file at its address"); }
      known_.push_back(b);
    }
  }
  // The allocator's free lists, rebuilt from the blocks in use. After a crash its header and the links inside free blocks may be
  // anything; ctree knows every block it uses (the meta block and what the newest commit points to), so the free lists are every
  // region less those blocks, split in halves as the allocator itself splits. Run at the start of every write transaction, under
  // the write lock, it also takes back blocks an interrupted transaction allocated.
  void rebuild_free(const std::vector<blk> &live) {
    if (!a_) return;
    auto *h = a_->get_header();
    std::vector<std::pair<char *, uint64_t>> L;
    for (const auto &b : live) if (b.p) L.push_back({b.p, block_size(b.bytes)});
    std::sort(L.begin(), L.end());
    for (size_t i = 1; i < L.size(); ++i) if (L[i].first < L[i - 1].first + L[i - 1].second) throw std::runtime_error("ctree: blocks in use overlap");
    for (auto &f : h->__free_list) f.__first = nullptr;
    size_t found = 0;
    for (int i = 12; i < 64; ++i) if (char *b = (char *)h->__free_list[i].__base) found += fill(h, b, i, L);
    if (found != L.size()) throw std::runtime_error("ctree: a block in use is outside the file's regions");
  }
private:
  static uint64_t block_size(uint64_t n) { uint64_t s = 16; while (s < n) s <<= 1; return s; } // as the allocator rounds
  template <class H> static size_t fill(H *h, char *p, int k, const std::vector<std::pair<char *, uint64_t>> &L) {
    uint64_t sz = uint64_t(1) << k;
    auto it = std::lower_bound(L.begin(), L.end(), std::make_pair(p, uint64_t(0)));
    if (it == L.end() || it->first >= p + sz) { // nothing in use here: one free block
      using B = std::remove_pointer_t<decltype(h->__free_list[0].__first)>;
      B *x = (B *)p; x->__next = h->__free_list[k].__first; h->__free_list[k].__first = x; return 0;
    }
    if (it->first == p && it->second == sz) return 1;
    if (it->second >= sz || k <= 4) throw std::runtime_error("ctree: a block in use does not fit the allocator's layout");
    return fill(h, p, k - 1, L) + fill(h, p + sz / 2, k - 1, L);
  }
};

// Who is reading which commit, across processes: a small file beside the table (PATH-readers) with one slot per open handle. A
// handle owns its slot by an open-file-description lock on the slot's byte, which the kernel drops when the process dies, so a
// crashed reader never holds blocks back; the slot holds the oldest commit the handle is reading (0: none). A separate file, because
// the allocator's whole-file POSIX lock would conflict with these locks.
class readers {
  static const int N = 256;
  int fd_ = -1; char *map_ = nullptr; int mine_ = -1;
  std::atomic<uint64_t> &slot(int i) const { return *(std::atomic<uint64_t> *)(map_ + 64 * i); }
  static struct flock lk(int i, short type) { struct flock f; memset(&f, 0, sizeof f); f.l_type = type; f.l_whence = SEEK_SET; f.l_start = i; f.l_len = 1; return f; }
public:
  explicit readers(const std::string &path) {
    std::string p = path + "-readers";
    fd_ = ::open(p.c_str(), O_RDWR | O_CREAT, 0660);
    if (fd_ < 0) throw std::runtime_error("ctree: cannot open " + p);
    struct stat st; if (fstat(fd_, &st) || (st.st_size < 64 * N && ftruncate(fd_, 64 * N))) { ::close(fd_); throw std::runtime_error("ctree: cannot size " + p); }
    void *v = mmap(nullptr, 64 * N, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
    if (v == MAP_FAILED) { ::close(fd_); throw std::runtime_error("ctree: cannot map " + p); }
    map_ = (char *)v;
    for (int i = 0; i < N && mine_ < 0; ++i) { struct flock f = lk(i, F_WRLCK); if (fcntl(fd_, F_OFD_SETLK, &f) == 0) mine_ = i; }
    if (mine_ < 0) { munmap(map_, 64 * N); ::close(fd_); throw std::runtime_error("ctree: more than 256 handles open on " + path); }
    slot(mine_).store(0);
  }
  ~readers() { slot(mine_).store(0); munmap(map_, 64 * N); ::close(fd_); }
  readers(const readers &) = delete; readers &operator=(const readers &) = delete;
  void publish(uint64_t s) { slot(mine_).store(s, std::memory_order_seq_cst); }
  // The oldest commit another handle is reading, or UINT64_MAX.
  uint64_t oldest() const {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    uint64_t m = UINT64_MAX;
    for (int i = 0; i < N; ++i) {
      if (i == mine_) continue;
      uint64_t s = slot(i).load(std::memory_order_seq_cst); if (!s || s >= m) continue;
      struct flock f = lk(i, F_WRLCK);
      if (fcntl(fd_, F_OFD_GETLK, &f) == 0 && f.l_type == F_UNLCK) continue; // its owner is gone
      m = s;
    }
    return m;
  }
};
} // namespace detail

// The sorted run, read in place. Layout (sections 8-byte aligned):
//   "CTREE004", u64 nrows, u64 ncols, u64 bytes, u64 rowoff_at, u64 col_at[ncols], u64 col_n[ncols]
//   rowoff: u64[nrows+1], where each row starts; then the rows (detail::row_at)
//   col c >= 1: u32 row numbers of the rows whose column c is not null, by (key, row number). Column 0 needs none: it is the run's order.
class run {
  const char *base_ = nullptr; uint64_t n_ = 0, ncols_ = 0; const uint64_t *rowoff_ = nullptr;
  std::vector<const uint32_t *> idx_; std::vector<uint64_t> idxn_;
public:
  void bind(const char *base) {
    base_ = base; n_ = ncols_ = 0; idx_.clear(); idxn_.clear(); if (!base) return;
    if (memcmp(base, "CTREE004", 8)) throw std::runtime_error("ctree: the run is damaged");
    const uint64_t *h = (const uint64_t *)base; n_ = h[1]; ncols_ = h[2]; rowoff_ = (const uint64_t *)(base + h[4]);
    idx_.assign(ncols_, nullptr); idxn_.assign(ncols_, 0);
    for (uint64_t c = 0; c < ncols_; ++c) { idx_[c] = (const uint32_t *)(base + h[5 + c]); idxn_[c] = h[5 + ncols_ + c]; }
  }
  uint64_t size() const { return n_; }
  uint64_t ncols() const { return ncols_; }
  detail::row_at row(uint64_t r) const { return {base_ + rowoff_[r]}; }
  uint32_t width(uint64_t r) const { return row(r).width(); }
  std::string_view key(uint64_t r, size_t c) const { return row(r).key(c); }
  const uint32_t *index(size_t c) const { return c < ncols_ ? idx_[c] : nullptr; }
  uint64_t index_size(size_t c) const { return c < ncols_ ? idxn_[c] : 0; }
  // The row's number, if it is in the run.
  bool find(detail::row_at e, uint64_t &at) const {
    uint64_t a = 0, b = n_;
    while (a < b) {
      uint64_t h = a + (b - a) / 2; int k = detail::cmp_rows(row(h), e);
      if (k == 0) { at = h; return true; }
      if (k < 0) a = h + 1; else b = h;
    }
    return false;
  }

  // The bytes a run of these rows (sorted, no duplicates) needs, and the run written into p.
  static void layout(const std::vector<detail::row_at> &rows, uint64_t &bytes, std::vector<uint64_t> &off, uint64_t &rowoff_at, uint64_t &nc) {
    uint64_t n = rows.size(); nc = 0;
    if (n >= (uint64_t(1) << 32)) throw std::length_error("ctree: more than 2^32 rows in one run");
    for (const auto &x : rows) nc = std::max<uint64_t>(nc, x.width());
    auto al = [](uint64_t x) { return (x + 7) & ~uint64_t(7); };
    uint64_t at = al(8 + 8 * 4 + 16 * nc); rowoff_at = at; at += 8 * (n + 1);
    off.resize(n + 1); for (uint64_t i = 0; i < n; ++i) { off[i] = at; at += rows[i].bytes(); } off[n] = at; at = al(at);
    for (uint64_t c = 1; c < nc; ++c) { uint64_t k = 0; for (const auto &x : rows) k += !x.key(c).empty(); at = al(at + 4 * k); }
    bytes = at;
  }
  static void write(char *b, const std::vector<detail::row_at> &rows, uint64_t bytes, const std::vector<uint64_t> &off, uint64_t rowoff_at, uint64_t nc) {
    uint64_t n = rows.size(); auto al = [](uint64_t x) { return (x + 7) & ~uint64_t(7); };
    memset(b, 0, al(8 + 8 * 4 + 16 * nc));
    memcpy(b, "CTREE004", 8); uint64_t *h = (uint64_t *)b; h[1] = n; h[2] = nc; h[3] = bytes; h[4] = rowoff_at;
    memcpy(b + rowoff_at, off.data(), 8 * (n + 1));
    for (uint64_t i = 0; i < n; ++i) memcpy(b + off[i], rows[i].p, rows[i].bytes());
    uint64_t at = al(off[n]);
    h[5] = rowoff_at; h[5 + nc] = 0;
    for (uint64_t c = 1; c < nc; ++c) {
      uint32_t *l = (uint32_t *)(b + at); uint64_t k = 0;
      for (uint64_t i = 0; i < n; ++i) if (!rows[i].key(c).empty()) l[k++] = (uint32_t)i;
      std::sort(l, l + k, [&](uint32_t x, uint32_t y) { int q = rows[x].key(c).compare(rows[y].key(c)); return q < 0 || (q == 0 && x < y); });
      h[5 + c] = at; h[5 + nc + c] = k; at = al(at + 4 * k);
    }
  }
};

namespace detail {
// What one commit holds, as this process reads it: the run, and the change buffer applied to it (rows of the run erased since the
// run was written, rows inserted through the buffer and still there). Built once per commit and kept up to date by applying only
// the buffer records added since; shared with snapshots, and copied before a change if one holds it.
struct view {
  commit_rec c{};
  ctree::run r;
  std::vector<uint64_t> dead; uint64_t ndead = 0;   // per row of the run: erased
  std::unordered_map<std::string, uint32_t> bufpos; // rows inserted through the buffer and live: bytes -> index in ins
  std::vector<uint64_t> ins; std::vector<char> live; // the buffer's insert records in order: offset, still live
  uint64_t applied = 0;                             // buffer bytes applied
  bool is_dead(uint64_t i) const { return ndead && (dead[i / 64] >> (i % 64) & 1); }
  void set_dead(uint64_t i, bool d) {
    uint64_t m = uint64_t(1) << (i % 64); bool was = dead[i / 64] & m;
    if (d && !was) { dead[i / 64] |= m; ++ndead; } else if (!d && was) { dead[i / 64] &= ~m; --ndead; }
  }
  uint64_t size() const { return r.size() - ndead + bufpos.size(); }
  void apply(uint64_t upto) {
    for (uint64_t at = applied; at < upto;) {
      uint32_t kind; memcpy(&kind, c.buf + at, 4); row_at w{c.buf + at + 4}; uint64_t i;
      if (r.find(w, i)) set_dead(i, kind != 1);
      else if (kind == 1) { std::string b(w.whole()); if (!bufpos.count(b)) { bufpos.emplace(std::move(b), (uint32_t)ins.size()); ins.push_back(at); live.push_back(1); } }
      else { auto it = bufpos.find(std::string(w.whole())); if (it != bufpos.end()) { live[it->second] = 0; bufpos.erase(it); } }
      at += 4 + w.bytes();
    }
    applied = upto;
  }
  static std::shared_ptr<view> build(const commit_rec &c) {
    auto v = std::make_shared<view>(); v->c = c; v->r.bind(c.run); v->dead.assign(v->r.size() / 64 + 1, 0); v->apply(c.buf_used); return v;
  }
};
} // namespace detail

// How hard a commit tries to reach the disk. full: the commit survives a power loss or an operating-system crash once commit()
// returns (two fdatasyncs per commit). process: it survives the process being killed at any moment, but a power loss may lose the
// last commits (never the table: it comes back as an earlier commit).
enum class durability { full, process };

// ---------------------------------------------------------------- the table
class table {
public:
  using row = std::vector<value>;
  using erow = std::vector<std::string>; // a row as keys

  // A row handed to a search's callback. Valid during the callback only.
  class row_ref {
    friend class table;
    detail::row_at r_;
  public:
    size_t size() const { return r_.width(); }
    std::string_view key(size_t c) const { return r_.key(c); }
    value operator[](size_t c) const { return value_of(key(c)); }
    row values() const { row v; for (size_t c = 0; c < size(); ++c) v.push_back((*this)[c]); return v; }
    std::string_view text(size_t c) const { auto k = key(c); return k.size() && (unsigned char)k[0] == TAG_TEXT ? k.substr(1) : std::string_view(); }
    // Column c as an integer, without making a value: the number if it is a whole number within int64, otherwise dflt.
    int64_t integer(size_t c, int64_t dflt = 0) const {
      auto k = key(c);
      if (k.size() >= 2 && k.size() <= 9 && (unsigned char)k[0] == TAG_NUM) {
        // D without a call to memcpy: the 8 bytes that end where the key ends, shifted up. Those bytes are inside the stored row or
        // the block before it (a run starts with its header, a buffer record with its 4-byte kind and the row header), so the
        // read never leaves the block.
        uint64_t x = detail::get64(k.data() + k.size() - 8) << (8 * (9 - k.size()));
        double d = detail::unflip_double(x); return detail::int_valued(d) ? (int64_t)d : dflt;
      }
      double d; unsigned rem; if (!detail::num_parts(k, d, rem)) return dflt;
      if (rem) return (int64_t)((__int128)d + rem);
      return detail::int_valued(d) ? (int64_t)d : dflt;
    }
  };

  // A write transaction: insert, erase, merge and bulk_load on the table go into it, and the table's searches see them, until
  // commit() makes them the table's new state at once, or rollback() (or the destructor) drops them. One at a time per file: begin()
  // waits for another process's transaction to end. Calls on a table with no open transaction are each a transaction of their own.
  class transaction {
    friend class table;
    table *t_;
    explicit transaction(table &t) : t_(&t) { t.begin_tx(); }
  public:
    transaction(transaction &&o) noexcept : t_(o.t_) { o.t_ = nullptr; }
    transaction &operator=(transaction &&) = delete;
    ~transaction() { if (t_) try { t_->rollback_tx(); } catch (...) {} }
    void commit() { table *t = t_; t_ = nullptr; t->commit_tx(); }
    void rollback() { table *t = t_; t_ = nullptr; t->rollback_tx(); }
    uint64_t base() const { return t_->base_.seq; } // the commit it started from
  };

  // A read view fixed at one commit: later commits, from this process or any other, do not change what it sees, and the blocks it
  // reads are not freed while it lives. It must not outlive its table.
  class snapshot {
    friend class table;
    const table *t_; std::shared_ptr<detail::view> v_;
    snapshot(const table *t, std::shared_ptr<detail::view> v) : t_(t), v_(std::move(v)) {}
  public:
    snapshot(snapshot &&o) noexcept : t_(o.t_), v_(std::move(o.v_)) { o.t_ = nullptr; }
    snapshot &operator=(snapshot &&) = delete;
    ~snapshot() { if (t_) { std::lock_guard<std::mutex> g(t_->mu_); t_->unpin(v_->c.seq); } }
    uint64_t seq() const { return v_->c.seq; }
    size_t size() const { return v_->size(); }
    bool contains(const row &r) const { return table::contains_in(*v_, r); }
    template <class F> size_t search(const expr &q, F &&f) const { return table::search_in(*v_, q, f); }
    size_t count(const expr &q) const { return table::count_in(*v_, q); }
    std::string explain(const expr &q) const { return table::explain_in(*v_, q); }
  };

  // A table in memory.
  table() : ar_(new detail::arena) { init(""); }
  // A table in a file: opened if it exists, made if not. read_only maps the file privately, so nothing can reach it; changing such a
  // table throws. Many processes may open one file, readers and writers alike (one write transaction at a time); each handle uses
  // a slot in PATH-readers.
  explicit table(const std::string &path, bool read_only = false, durability d = durability::full)
    : ar_(new detail::arena(path, read_only)), ro_(read_only), dur_(d) { init(path); }
  ~table() {
    if (tx_) try { rollback_tx(); } catch (...) {}
    if (!ar_->mapped() && m_) {
      detail::commit_rec c = latest();
      const detail::pend_ent *pe = (const detail::pend_ent *)c.pend;
      for (uint64_t i = 0; i < c.pend_n; ++i) ar_->free(pe[i].p, pe[i].bytes);
      ar_->free(c.run, c.run_bytes); ar_->free(c.buf, c.buf_cap); ar_->free(c.pend, c.pend_bytes); delete m_;
    }
  }
  table(const table &) = delete; table &operator=(const table &) = delete;

  static erow encode(const row &v) {
    erow e; e.reserve(v.size()); for (const auto &x : v) e.push_back(key_of(x));
    while (!e.empty() && e.back().empty()) e.pop_back();
    return e;
  }
  bool mapped() const { return ar_->mapped(); }

  transaction begin() { return transaction(*this); }
  snapshot snap() const {
    std::lock_guard<std::mutex> g(mu_);
    if (tx_) { pin(base_.seq); try { return snapshot(this, detail::view::build(base_)); } catch (...) { unpin(base_.seq); throw; } }
    detail::commit_rec c = pin_latest();
    try { refresh(c); } catch (...) { unpin(c.seq); throw; }
    return snapshot(this, cur_);
  }
  bool in_transaction() const { return tx_; }
  uint64_t committed() const { return latest().seq; } // the newest commit's number
  uint64_t waiting() const { return latest().pend_n; }  // blocks the newest commit no longer uses, kept for older readers

  size_t size() const { reading g(this); return g.v->size(); }
  bool insert(const row &v) { return insert_keys(encode(v)); }
  bool insert_keys(erow e) { return autotx([&] { return tx_insert(std::move(e)); }); }
  bool erase(const row &v) { return autotx([&] { return tx_erase(v); }); }
  bool contains(const row &v) const { reading g(this); return contains_in(*g.v, v); }
  // Fold the change buffer into a new sorted run.
  void merge() { autotx([&] { tx_merge(); return true; }); }
  // Load many rows at once (much faster than inserting them one by one): they join the rows already there.
  void bulk_load(const std::vector<erow> &rows) { autotx([&] { tx_bulk(rows); return true; }); }

  // Every row for which q is true, handed to f(row_ref). f may return void, or bool false to stop. Returns how many were handed.
  // Reads the newest commit (or, inside a transaction, the transaction's state).
  template <class F> size_t search(const expr &q, F &&f) const { reading g(this); return search_in(*g.v, q, f); }
  size_t count(const expr &q) const { reading g(this); return count_in(*g.v, q); }
  // How a query will be answered, for tests and tuning.
  std::string explain(const expr &q) const { reading g(this); return explain_in(*g.v, q); }
  size_t buffered() const { reading g(this); return g.v->bufpos.size(); }

private:
  std::unique_ptr<detail::arena> ar_; bool ro_ = false; durability dur_ = durability::process;
  std::unique_ptr<detail::readers> rd_;    // in a file: this handle's reader slot
  detail::meta *m_ = nullptr;              // the two commit records
  mutable std::mutex mu_;                  // guards cur_ and pins_ for searches from several threads
  mutable std::shared_ptr<detail::view> cur_; // the newest commit seen, or the open transaction's state
  mutable std::multiset<uint64_t> pins_;   // commits this handle is reading: searches under way and snapshots
  bool tx_ = false, changed_ = false;
  detail::commit_rec base_{};              // the commit the open transaction started from
  std::vector<detail::pend_ent> pend_;     // base_'s list of blocks waiting to be freed
  std::vector<detail::blk> txnew_, retire_; // blocks the transaction allocated; committed blocks it no longer uses

  // A read: the open transaction's state, or the newest commit, pinned while the read lasts.
  struct reading {
    const table *t; std::shared_ptr<detail::view> v; uint64_t pinned = 0;
    explicit reading(const table *t0) : t(t0) {
      if (t->tx_) { v = t->cur_; return; }
      std::lock_guard<std::mutex> g(t->mu_);
      detail::commit_rec c = t->pin_latest(); pinned = c.seq;
      try { t->refresh(c); } catch (...) { t->unpin(c.seq); throw; }
      v = t->cur_;
    }
    ~reading() { if (pinned) { std::lock_guard<std::mutex> g(t->mu_); t->unpin(pinned); } }
  };

  void init(const std::string &path) {
    if (!ar_->mapped()) {
      m_ = new detail::meta; memset((void *)m_, 0, sizeof *m_); memcpy(m_->magic, "CTREE005", 8); m_->bytes = sizeof *m_;
      detail::commit_rec c{}; c.seq = 1; c.check = detail::checksum(c); m_->slot[1] = c; return;
    }
    rd_.reset(new detail::readers(path));
    m_ = (detail::meta *)ar_->root();
    if (!m_) {
      if (ro_) throw std::runtime_error("ctree: an empty file cannot be opened read-only");
      ar_->hold();
      try {
        m_ = (detail::meta *)ar_->root();
        if (!m_) { // a new table: the meta block reaches the disk before the root points to it
          detail::meta *m = (detail::meta *)ar_->alloc(sizeof(detail::meta));
          memset((void *)m, 0, sizeof *m); memcpy(m->magic, "CTREE005", 8); m->bytes = sizeof *m;
          detail::commit_rec c{}; c.seq = 1; c.check = detail::checksum(c); m->slot[1] = c;
          ar_->flush(); ar_->set_root(m); ar_->flush(); m_ = m;
        }
      } catch (...) { ar_->release(); throw; }
      ar_->release();
    }
    if (memcmp(m_->magic, "CTREE005", 8)) throw std::runtime_error("ctree: the file holds something else (or an older ctree format)");
  }
  void writable() const { if (ro_) throw std::runtime_error("ctree: the table was opened read-only"); }
  void flush() { if (dur_ == durability::full) ar_->flush(); }

  // The newest commit whose record is whole. A record being written fails its checksum, and the other one is then the newest.
  detail::commit_rec latest() const {
    for (long tries = 0;; ++tries) {
      detail::commit_rec s[2]; memcpy((void *)s, (const void *)m_->slot, sizeof s); std::atomic_thread_fence(std::memory_order_seq_cst);
      bool ok0 = s[0].seq && s[0].check == detail::checksum(s[0]), ok1 = s[1].seq && s[1].check == detail::checksum(s[1]);
      if (ok0 || ok1) return ok0 && (!ok1 || s[0].seq > s[1].seq) ? s[0] : s[1];
      if (tries > 10000000) throw std::runtime_error("ctree: no whole commit record");
    }
  }
  // Pins (under mu_). The slot shows the oldest commit this handle reads. A reader pins the newest commit, then checks it is still
  // the newest: a writer frees a block only after the commit that stopped using it, and only if no slot shows an older commit, so a
  // pin that passes the check is seen by every writer that could free what it reads.
  void publish() const { if (rd_) rd_->publish(pins_.empty() ? 0 : *pins_.begin()); }
  void pin(uint64_t s) const { pins_.insert(s); publish(); }
  void unpin(uint64_t s) const { auto it = pins_.find(s); if (it != pins_.end()) pins_.erase(it); publish(); }
  detail::commit_rec pin_latest() const {
    for (;;) {
      detail::commit_rec c = latest(); pin(c.seq); std::atomic_thread_fence(std::memory_order_seq_cst);
      if (latest().seq == c.seq) return c;
      unpin(c.seq);
    }
  }
  // cur_ brought to commit c: the buffer records added since applied, or built anew when the run has changed.
  void refresh(const detail::commit_rec &c) const {
    if (cur_ && cur_->c.seq == c.seq) return;
    ar_->sync(false);
    if (cur_ && cur_->c.epoch == c.epoch && c.buf_used >= cur_->applied) {
      if (cur_.use_count() > 1) cur_ = std::make_shared<detail::view>(*cur_);
      cur_->c = c; cur_->apply(c.buf_used);
    } else cur_ = detail::view::build(c);
  }

  // ---- write transactions
  template <class G> bool autotx(G &&g) {
    writable();
    if (tx_) return g();
    begin_tx();
    bool r;
    try { r = g(); } catch (...) { try { rollback_tx(); } catch (...) {} throw; }
    commit_tx(); return r;
  }
  void begin_tx() {
    writable(); if (tx_) throw std::logic_error("ctree: a transaction is already open on this table");
    ar_->hold();
    try {
      ar_->sync(true);
      base_ = latest();
      const detail::pend_ent *pe = (const detail::pend_ent *)base_.pend;
      if (ar_->mapped()) {
        std::vector<detail::blk> live = {{(char *)m_, sizeof(detail::meta)}, {base_.run, base_.run_bytes}, {base_.buf, base_.buf_cap}, {base_.pend, base_.pend_bytes}};
        for (uint64_t i = 0; i < base_.pend_n; ++i) live.push_back({pe[i].p, pe[i].bytes});
        ar_->rebuild_free(live);
      }
      { std::lock_guard<std::mutex> g(mu_); refresh(base_); if (cur_.use_count() > 1) cur_ = std::make_shared<detail::view>(*cur_); }
      pend_.assign(pe, pe + base_.pend_n); txnew_.clear(); retire_.clear(); changed_ = false; tx_ = true;
    } catch (...) { ar_->release(); throw; }
  }
  void commit_tx() {
    if (!tx_) throw std::logic_error("ctree: no transaction is open");
    if (!changed_) { tx_ = false; pend_.clear(); retire_.clear(); ar_->release(); return; } // nothing to commit
    detail::commit_rec w = cur_->c; w.seq = base_.seq + 1; bool written = false;
    std::vector<detail::pend_ent> gone;
    try {
      // Blocks of earlier commits that no reader needs any more leave the list, and are freed once this commit is in place. The
      // committed blocks this transaction stopped using join it. Only the writer reads the list, so the old list is freed at once.
      uint64_t oldest = base_.seq;
      { std::lock_guard<std::mutex> g(mu_); if (!pins_.empty()) oldest = std::min(oldest, *pins_.begin()); }
      if (rd_) oldest = std::min(oldest, rd_->oldest());
      std::vector<detail::pend_ent> keep;
      for (const auto &e : pend_) (e.retired <= oldest ? gone : keep).push_back(e);
      for (const auto &b : retire_) keep.push_back({b.p, b.bytes, w.seq});
      if (!gone.empty() || !retire_.empty()) {
        if (base_.pend) gone.push_back({base_.pend, base_.pend_bytes, 0});
        w.pend = nullptr; w.pend_bytes = 0; w.pend_n = keep.size();
        if (!keep.empty()) { w.pend_bytes = keep.size() * sizeof(detail::pend_ent); w.pend = tx_alloc(w.pend_bytes); memcpy(w.pend, keep.data(), w.pend_bytes); }
      }
      flush();                 // the new blocks, the buffer's new records and the allocator's header reach the disk first,
      w.check = detail::checksum(w);
      memcpy((void *)&m_->slot[w.seq % 2], &w, sizeof w); written = true;
      std::atomic_thread_fence(std::memory_order_seq_cst);
      flush();                 // then the commit record
    } catch (...) {
      if (!written) { try { rollback_tx(); } catch (...) {} throw; }
      finish_commit(w, {}); throw;   // visible already; its frees are left to the next transaction's rebuild
    }
    finish_commit(w, gone);
  }
  void finish_commit(const detail::commit_rec &w, const std::vector<detail::pend_ent> &gone) {
    base_ = w; cur_->c = w; cur_->applied = w.buf_used;
    tx_ = false; txnew_.clear(); retire_.clear(); pend_.clear();
    for (const auto &g : gone) ar_->free(g.p, g.bytes);
    ar_->release();
  }
  void rollback_tx() {
    if (!tx_) return;
    tx_ = false;
    try {
      for (const auto &b : txnew_) ar_->free(b.p, b.bytes);
      txnew_.clear(); retire_.clear(); pend_.clear();
      std::lock_guard<std::mutex> g(mu_); cur_ = detail::view::build(base_);
    } catch (...) { cur_.reset(); ar_->release(); throw; }
    ar_->release();
  }
  char *tx_alloc(uint64_t n) { char *p = ar_->alloc(n); txnew_.push_back({p, n}); return p; }
  // A block the transaction no longer needs: freed now if the transaction made it, otherwise kept until no reader needs it.
  void tx_drop(char *p, uint64_t n) {
    if (!p) return;
    for (size_t i = 0; i < txnew_.size(); ++i) if (txnew_[i].p == p) { ar_->free(p, n); txnew_.erase(txnew_.begin() + i); return; }
    retire_.push_back({p, n});
  }
  void tx_append(uint32_t kind, const std::string &b) {
    detail::commit_rec &w = cur_->c; uint64_t need = 4 + b.size();
    if (w.buf_used + need > w.buf_cap) {
      uint64_t cap = std::max<uint64_t>({uint64_t(1) << 16, 2 * w.buf_cap, w.buf_used + need});
      char *nb = tx_alloc(cap); if (w.buf_used) memcpy(nb, w.buf, w.buf_used);
      tx_drop(w.buf, w.buf_cap); w.buf = nb; w.buf_cap = cap;
    }
    changed_ = true;
    memcpy(w.buf + w.buf_used, &kind, 4); memcpy(w.buf + w.buf_used + 4, b.data(), b.size());
    w.buf_used += need; ++w.buf_recs;
  }
  bool tx_insert(erow e) {
    while (!e.empty() && e.back().empty()) e.pop_back();
    std::string b = detail::row_bytes(e); detail::view &v = *cur_; uint64_t i;
    if (v.r.find({b.data()}, i)) { if (!v.is_dead(i)) return false; tx_append(1, b); v.set_dead(i, false); }
    else {
      if (v.bufpos.count(b)) return false;
      uint64_t at = v.c.buf_used; tx_append(1, b);
      v.bufpos.emplace(b, (uint32_t)v.ins.size()); v.ins.push_back(at); v.live.push_back(1);
    }
    v.applied = v.c.buf_used; maybe_merge(); return true;
  }
  bool tx_erase(const row &r) {
    std::string b = detail::row_bytes(encode(r)); detail::view &v = *cur_; uint64_t i;
    if (v.r.find({b.data()}, i)) { if (v.is_dead(i)) return false; tx_append(2, b); v.set_dead(i, true); }
    else { auto it = v.bufpos.find(b); if (it == v.bufpos.end()) return false; tx_append(2, b); v.live[it->second] = 0; v.bufpos.erase(it); }
    v.applied = v.c.buf_used; maybe_merge(); return true;
  }
  void maybe_merge() { if (cur_->c.buf_recs > std::max<uint64_t>(4096, cur_->r.size() / 16)) tx_merge(); }
  void tx_merge() {
    detail::view &v = *cur_; if (!v.c.buf_recs && !v.ndead) return;
    std::vector<detail::row_at> add;
    for (size_t j = 0; j < v.ins.size(); ++j) if (v.live[j]) add.push_back({v.c.buf + v.ins[j] + 4});
    std::sort(add.begin(), add.end(), [](detail::row_at a, detail::row_at b) { return detail::cmp_rows(a, b) < 0; });
    std::vector<detail::row_at> all; all.reserve(v.size()); size_t b = 0;
    for (uint64_t i = 0; i < v.r.size(); ++i) {
      if (v.is_dead(i)) continue;
      detail::row_at e = v.r.row(i);
      while (b < add.size() && detail::cmp_rows(add[b], e) < 0) all.push_back(add[b++]);
      all.push_back(e);
    }
    while (b < add.size()) all.push_back(add[b++]);
    tx_install(all);
  }
  void tx_bulk(const std::vector<erow> &rows) {
    std::vector<std::string> bytes; bytes.reserve(rows.size());
    for (auto e : rows) { while (!e.empty() && e.back().empty()) e.pop_back(); bytes.push_back(detail::row_bytes(e)); }
    detail::view &v = *cur_;
    std::vector<detail::row_at> all; all.reserve(bytes.size() + v.size());
    for (const auto &s : bytes) all.push_back({s.data()});
    for (uint64_t i = 0; i < v.r.size(); ++i) if (!v.is_dead(i)) all.push_back(v.r.row(i));
    for (size_t j = 0; j < v.ins.size(); ++j) if (v.live[j]) all.push_back({v.c.buf + v.ins[j] + 4});
    std::sort(all.begin(), all.end(), [](detail::row_at a, detail::row_at b) { return detail::cmp_rows(a, b) < 0; });
    all.erase(std::unique(all.begin(), all.end(), [](detail::row_at a, detail::row_at b) { return detail::cmp_rows(a, b) == 0; }), all.end());
    tx_install(all);
  }
  // A new run of these rows (sorted, no duplicates; they may point into the old run and buffer) and an empty buffer.
  void tx_install(const std::vector<detail::row_at> &rows) {
    uint64_t bytes, rowoff_at, nc; std::vector<uint64_t> off; run::layout(rows, bytes, off, rowoff_at, nc);
    char *b = tx_alloc(bytes); run::write(b, rows, bytes, off, rowoff_at, nc); changed_ = true;
    detail::commit_rec c = cur_->c;
    tx_drop(c.run, c.run_bytes); tx_drop(c.buf, c.buf_cap); // the rows are copied: the old blocks can go
    c.run = b; c.run_bytes = bytes; c.buf = nullptr; c.buf_cap = c.buf_used = c.buf_recs = 0; ++c.epoch;
    cur_ = detail::view::build(c);
  }

  // ---- reading one view
  static bool contains_in(const detail::view &v, const row &r) {
    std::string b = detail::row_bytes(encode(r)); uint64_t i;
    if (v.r.find({b.data()}, i)) return !v.is_dead(i);
    return v.bufpos.count(b) > 0;
  }
  template <class F> static size_t search_in(const detail::view &v, const expr &q, F &&f) {
    const run &R = v.r;
    expr n = detail::simplify(detail::normalize(q, false));
    size_t k = 0; row_ref rr;
    auto give = [&]() -> bool {
      ++k;
      if constexpr (std::is_same_v<decltype(f(rr)), bool>) return f(rr); else { f(rr); return true; }
    };
    plan p = make_plan(R, n);
    auto one = [&](uint64_t i) -> bool { if (v.is_dead(i) || !(p.exact || test(n, R.row(i)))) return true; rr.r_ = R.row(i); return give(); };
    if (p.full) { for (uint64_t i = 0; i < R.size(); ++i) if (!one(i)) return k; }
    else if (p.parts.size() == 1) {
      const part &s = p.parts[0]; const uint32_t *l = s.col ? R.index(s.col) : nullptr;
      if (p.exact && !s.col && !v.ndead) { // the common case, one stretch of the run that is the answer: a tight loop
        if (s.b < s.e) { // rows of the run lie back to back, so the next row starts where this one ends
          rr.r_ = R.row(s.b);
          for (uint64_t j = s.b; j < s.e; ++j) { if (!give()) return k; rr.r_.p += rr.r_.bytes(); }
        }
      } else
      for (uint64_t j = s.b; j < s.e; ++j) if (!one(l ? l[j] : j)) return k;
    } else if (!p.parts.empty()) {
      std::vector<uint32_t> ids;
      for (const auto &s : p.parts) for (uint64_t j = s.b; j < s.e; ++j) ids.push_back(s.col ? R.index(s.col)[j] : (uint32_t)j);
      std::sort(ids.begin(), ids.end()); ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
      for (uint32_t i : ids) if (!one(i)) return k;
    }
    for (size_t j = 0; j < v.ins.size(); ++j)
      if (v.live[j]) { detail::row_at r{v.c.buf + v.ins[j] + 4}; if (test(n, r)) { rr.r_ = r; if (!give()) return k; } }
    return k;
  }
  static size_t count_in(const detail::view &v, const expr &q) {
    if (!v.ndead && v.bufpos.empty()) { // one stretch that is the whole answer is counted without reading it
      expr n = detail::simplify(detail::normalize(q, false)); plan p = make_plan(v.r, n);
      if (p.exact && p.full) return v.r.size();
      if (p.exact && p.parts.size() == 1) return p.parts[0].e - p.parts[0].b;
    }
    return search_in(v, q, [](const row_ref &) {});
  }
  static std::string explain_in(const detail::view &v, const expr &q) {
    expr n = detail::simplify(detail::normalize(q, false)); plan p = make_plan(v.r, n);
    std::string s = p.full ? "full scan" : std::to_string(p.parts.size()) + " stretch(es):";
    for (const auto &x : p.parts) s += " " + std::string(x.col ? "col " + std::to_string(x.col) : "rows") + "[" + std::to_string(x.b) + "," + std::to_string(x.e) + ")";
    return s + (p.exact ? ", exact" : ", rows tested");
  }
  static int cmp_prefix(const run &R, uint64_t i, const std::vector<std::string_view> &e) {
    detail::row_at r = R.row(i);
    for (size_t c = 0; c < e.size(); ++c) { int k = r.key(c).compare(e[c]); if (k) return k; }
    return 0;
  }

  struct part { size_t col = 0; uint64_t b = 0, e = 0; }; // col 0: rows [b,e) of the run; col c: entries [b,e) of column c's list
  struct plan { bool full = false, exact = false; std::vector<part> parts; uint64_t cost() const { uint64_t s = 0; for (auto &p : parts) s += p.e - p.b; return s; } };

  // Rows [b,e) whose columns 0..k-1 equal eq and whose column k lies in r (r may be null: no condition on column k).
  static part prefix_part(const run &R, const std::vector<std::string_view> &eq, const expr *r) {
    auto lower = [&](std::vector<std::string_view> probe, bool strict) { // first row with prefix > probe (strict) or >= probe
      uint64_t a = 0, b = R.size();
      while (a < b) { uint64_t h = a + (b - a) / 2; int k = cmp_prefix(R, h, probe); if (k < 0 || (strict && k == 0)) a = h + 1; else b = h; }
      return a;
    };
    std::vector<std::string_view> lo = eq, hi = eq; bool lo_strict = false, hi_strict = true;
    if (r) { lo.push_back(r->lo); lo_strict = !r->lo_in; hi.push_back(r->hi); hi_strict = r->hi_in; }
    part p; p.col = 0; p.b = lower(lo, lo_strict); p.e = std::max(p.b, lower(hi, hi_strict)); return p;
  }
  static part column_part(const run &R, const expr &r) {
    const uint32_t *l = R.index(r.col); uint64_t n = R.index_size(r.col);
    auto lower = [&](std::string_view v, bool strict) {
      uint64_t a = 0, b = n;
      while (a < b) { uint64_t h = a + (b - a) / 2; int k = R.key(l[h], r.col).compare(v); if (k < 0 || (strict && k == 0)) a = h + 1; else b = h; }
      return a;
    };
    part p; p.col = r.col; p.b = lower(r.lo, !r.lo_in); p.e = std::max(p.b, lower(r.hi, r.hi_in)); return p;
  }
  static plan make_plan(const run &R, const expr &n) {
    plan p;
    switch (n.kind) {
    case expr::TRUE_: p.full = p.exact = true; return p;
    case expr::FALSE_: p.exact = true; return p;
    case expr::RANGE: {
      if (n.col == 0) p.parts.push_back(prefix_part(R, {}, &n)); else if (n.col < R.ncols()) p.parts.push_back(column_part(R, n));
      p.exact = true; return p;
    }
    case expr::OR: {
      p.exact = true;
      for (const auto &s : n.sub) {
        plan q = make_plan(R, s); if (q.full) { plan f; f.full = true; f.exact = false; return f; }
        p.exact = p.exact && q.exact; for (auto &x : q.parts) p.parts.push_back(x);
      }
      return p;
    }
    case expr::AND: {
      // The leading prefix: equalities on columns 0, 1, ... and then one range.
      std::vector<const expr *> byc;
      for (const auto &s : n.sub) if (s.kind == expr::RANGE) { if (byc.size() <= s.col) byc.resize(s.col + 1, nullptr); byc[s.col] = &s; }
      std::vector<std::string_view> eq; size_t used = 0; const expr *last = nullptr;
      for (size_t c = 0; c < byc.size() && byc[c]; ++c) {
        const expr *r = byc[c]; ++used;
        if (r->lo == r->hi && r->lo_in && r->hi_in) { eq.push_back(r->lo); continue; }
        last = r; break;
      }
      plan best; best.full = true;
      if (used) { best.full = false; best.parts.push_back(prefix_part(R, eq, last)); best.exact = used == n.sub.size(); }
      for (const auto &s : n.sub) {
        if (s.kind == expr::RANGE && s.col == 0) continue;
        plan q; if (s.kind == expr::RANGE) { if (s.col >= R.ncols()) { q.exact = true; } else q.parts.push_back(column_part(R, s)); }
        else if (s.kind == expr::OR) q = make_plan(R, s); else continue;
        if (q.full) continue;
        q.exact = false; // the AND has other conditions (simplify leaves at least two), so its rows are tested
        if (best.full || q.cost() < best.cost()) best = std::move(q);
      }
      if (best.full) best.exact = false;
      return best;
    }
    default: p.full = true; return p;
    }
  }
  static bool test(const expr &n, detail::row_at r) { return eval(n, [&](size_t c) { return r.key(c); }); }
  template <class K> static bool eval(const expr &n, const K &key) {
    switch (n.kind) {
    case expr::TRUE_: return true;
    case expr::FALSE_: return false;
    case expr::AND: for (const auto &s : n.sub) if (!eval(s, key)) return false; return true;
    case expr::OR: for (const auto &s : n.sub) if (eval(s, key)) return true; return false;
    case expr::RANGE: {
      std::string_view k = key(n.col);
      if (k.empty() || (unsigned char)k[0] != n.tag) return false;
      int a = k.compare(n.lo), b = k.compare(n.hi);
      return (a > 0 || (a == 0 && n.lo_in)) && (b < 0 || (b == 0 && n.hi_in));
    }
    default: return false;
    }
  }
};

} // namespace ctree
