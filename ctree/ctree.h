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
//   5. Inserts go to a small unsorted buffer that searches scan; when it grows past max(4096, rows/16) it is merged into the sorted run
//      and the column lists are rebuilt (amortized O(log n) per insert). Erasing a row of the run marks it deleted until the next merge.
//   6. A table can live in a file, through questrel::shared_memory_allocator: all its blocks are allocated in the file, which is
//      mapped at the same address every time, so opening a table is one mmap per block, with nothing read, parsed or rebuilt, and
//      every change is made in the file as it happens.
//
// Threads: any number of concurrent searches, or one writer alone (as with a std::container). One process opens a file for writing
// at a time; the allocator's lock covers allocation only. A crash during a merge can leave the file inconsistent (as with dtree).
#pragma once
#include <algorithm>
#include <cstdint>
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
// file). In a file, every block of the table is allocated by that allocator: the sorted run, the deleted-row bitmap, the insert
// buffer, and the small state record that points to them, kept as the allocator's root. The allocator maps the file at the same
// address in every process, so opening a table is mapping the file and nothing else, and every change is made in the file itself.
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

// Where the blocks come from: the heap, or the mapped file.
class arena {
  std::unique_ptr<questrel::shared_memory_allocator<char>> a_;
public:
  arena() = default;
  arena(const std::string &path, bool read_only) : a_(new questrel::shared_memory_allocator<char>(path.c_str(), read_only)) {}
  ~arena() { if (a_) a_->close(); }
  arena(const arena &) = delete; arena &operator=(const arena &) = delete;
  bool mapped() const { return (bool)a_; }
  char *alloc(size_t n) { // not zeroed: a block the allocator reuses keeps its old bytes
    if (a_) return a_->allocate(n);
    return (char *)::operator new(n, std::align_val_t(64));
  }
  void free(char *p, size_t n) { if (!p) return; if (a_) a_->deallocate(p, n); else ::operator delete(p, std::align_val_t(64)); }
  void *root() const { return a_ ? (void *)a_->get_root() : nullptr; }
  void set_root(void *p) { if (a_) a_->set_root((char *)p); }
};

// The table's state record (the allocator's root in a file).
struct state {
  char magic[8];                      // "CTREE003"
  char *run; uint64_t run_bytes;      // the sorted run (see run below)
  uint64_t *dead; uint64_t ndead;     // one bit per row of the run: erased since the last merge
  char *buf; uint64_t buf_cap, buf_used, buf_live; // the insert buffer: records of u32 live, then a row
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
        // the block before it (a run starts with its header, a buffer record with its 4-byte live flag and the row header), so the
        // read never leaves the block.
        uint64_t x = detail::get64(k.data() + k.size() - 8) << (8 * (9 - k.size()));
        double d = detail::unflip_double(x); return detail::int_valued(d) ? (int64_t)d : dflt;
      }
      double d; unsigned rem; if (!detail::num_parts(k, d, rem)) return dflt;
      if (rem) return (int64_t)((__int128)d + rem);
      return detail::int_valued(d) ? (int64_t)d : dflt;
    }
  };

  // A table in memory.
  table() : ar_(new detail::arena) { init(); }
  // A table in a file: opened if it exists, made if not. Changes are made in the file as they happen. read_only maps the file
  // privately, so nothing can reach it; changing such a table throws.
  explicit table(const std::string &path, bool read_only = false) : ar_(new detail::arena(path, read_only)), ro_(read_only) { init(); }
  ~table() {
    if (!ar_->mapped() && st_) { ar_->free(st_->run, st_->run_bytes); ar_->free((char *)st_->dead, dead_bytes()); ar_->free(st_->buf, st_->buf_cap); delete st_; }
  }
  table(const table &) = delete; table &operator=(const table &) = delete;

  static erow encode(const row &v) {
    erow e; e.reserve(v.size()); for (const auto &x : v) e.push_back(key_of(x));
    while (!e.empty() && e.back().empty()) e.pop_back();
    return e;
  }
  size_t size() const { return run_.size() - st_->ndead + st_->buf_live; }
  bool mapped() const { return ar_->mapped(); }

  bool insert(const row &v) { return insert_keys(encode(v)); }
  bool insert_keys(erow e) {
    writable(); while (!e.empty() && e.back().empty()) e.pop_back();
    std::string b = detail::row_bytes(e); uint64_t i;
    if (find({b.data()}, i)) { if (!dead(i)) return false; st_->dead[i / 64] &= ~(uint64_t(1) << (i % 64)); --st_->ndead; return true; }
    if (bufpos_.count(b)) return false;
    if (st_->buf_used + 4 + b.size() > st_->buf_cap) grow_buffer(4 + b.size());
    char *r = st_->buf + st_->buf_used; uint32_t live = 1; memcpy(r, &live, 4); memcpy(r + 4, b.data(), b.size());
    uint64_t at = st_->buf_used; st_->buf_used += 4 + b.size(); ++st_->buf_live; bufpos_.emplace(std::move(b), at);
    if (st_->buf_live > std::max<uint64_t>(4096, run_.size() / 16)) merge();
    return true;
  }
  bool erase(const row &v) {
    writable(); std::string b = detail::row_bytes(encode(v)); uint64_t i;
    if (find({b.data()}, i)) { if (dead(i)) return false; st_->dead[i / 64] |= uint64_t(1) << (i % 64); ++st_->ndead; return true; }
    auto it = bufpos_.find(b); if (it == bufpos_.end()) return false;
    uint32_t zero = 0; memcpy(st_->buf + it->second, &zero, 4); --st_->buf_live; bufpos_.erase(it); return true;
  }
  bool contains(const row &v) const { std::string b = detail::row_bytes(encode(v)); uint64_t i; if (find({b.data()}, i)) return !dead(i); return bufpos_.count(b) > 0; }

  // Fold the insert buffer and the deletions into a new sorted run.
  void merge() {
    writable(); if (!st_->buf_live && !st_->ndead && st_->buf_used == 0) return;
    std::vector<detail::row_at> add; for_buffer([&](detail::row_at r) { add.push_back(r); });
    std::sort(add.begin(), add.end(), [](detail::row_at a, detail::row_at b) { return detail::cmp_rows(a, b) < 0; });
    std::vector<detail::row_at> all; all.reserve(size()); size_t b = 0;
    for (uint64_t i = 0; i < run_.size(); ++i) {
      if (dead(i)) continue;
      detail::row_at e = run_.row(i);
      while (b < add.size() && detail::cmp_rows(add[b], e) < 0) all.push_back(add[b++]);
      all.push_back(e);
    }
    while (b < add.size()) all.push_back(add[b++]);
    rebuild(all);
  }
  // Load many rows at once (much faster than inserting them one by one): they join the rows already there.
  void bulk_load(const std::vector<erow> &rows) {
    writable();
    std::vector<std::string> bytes; bytes.reserve(rows.size());
    for (auto e : rows) { while (!e.empty() && e.back().empty()) e.pop_back(); bytes.push_back(detail::row_bytes(e)); }
    std::vector<detail::row_at> all; all.reserve(bytes.size() + size());
    for (const auto &s : bytes) all.push_back({s.data()});
    for (uint64_t i = 0; i < run_.size(); ++i) if (!dead(i)) all.push_back(run_.row(i));
    for_buffer([&](detail::row_at r) { all.push_back(r); });
    std::sort(all.begin(), all.end(), [](detail::row_at a, detail::row_at b) { return detail::cmp_rows(a, b) < 0; });
    all.erase(std::unique(all.begin(), all.end(), [](detail::row_at a, detail::row_at b) { return detail::cmp_rows(a, b) == 0; }), all.end());
    rebuild(all);
  }

  // Every row for which q is true, handed to f(row_ref). f may return void, or bool false to stop. Returns how many were handed.
  template <class F> size_t search(const expr &q, F &&f) const {
    expr n = detail::simplify(detail::normalize(q, false));
    size_t k = 0; row_ref rr;
    auto give = [&]() -> bool {
      ++k;
      if constexpr (std::is_same_v<decltype(f(rr)), bool>) return f(rr); else { f(rr); return true; }
    };
    plan p = make_plan(n);
    auto one = [&](uint64_t i) -> bool { if (dead(i) || !(p.exact || test(n, run_.row(i)))) return true; rr.r_ = run_.row(i); return give(); };
    if (p.full) { for (uint64_t i = 0; i < run_.size(); ++i) if (!one(i)) return k; }
    else if (p.parts.size() == 1) {
      const part &s = p.parts[0]; const uint32_t *l = s.col ? run_.index(s.col) : nullptr;
      if (p.exact && !s.col && !st_->ndead) { // the common case, one stretch of the run that is the answer: a tight loop
        if (s.b < s.e) { // rows of the run lie back to back, so the next row starts where this one ends
          rr.r_ = run_.row(s.b);
          for (uint64_t j = s.b; j < s.e; ++j) { if (!give()) return k; rr.r_.p += rr.r_.bytes(); }
        }
      } else
      for (uint64_t j = s.b; j < s.e; ++j) if (!one(l ? l[j] : j)) return k;
    } else if (!p.parts.empty()) {
      std::vector<uint32_t> ids;
      for (const auto &s : p.parts) for (uint64_t j = s.b; j < s.e; ++j) ids.push_back(s.col ? run_.index(s.col)[j] : (uint32_t)j);
      std::sort(ids.begin(), ids.end()); ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
      for (uint32_t i : ids) if (!one(i)) return k;
    }
    bool go = true;
    for_buffer([&](detail::row_at r) { if (go && test(n, r)) { rr.r_ = r; go = give(); } });
    return k;
  }
  size_t count(const expr &q) const {
    if (!st_->ndead && !st_->buf_live) { // one stretch that is the whole answer is counted without reading it
      expr n = detail::simplify(detail::normalize(q, false)); plan p = make_plan(n);
      if (p.exact && p.full) return run_.size();
      if (p.exact && p.parts.size() == 1) return p.parts[0].e - p.parts[0].b;
    }
    return search(q, [](const row_ref &) {});
  }
  // How a query will be answered, for tests and tuning.
  std::string explain(const expr &q) const {
    expr n = detail::simplify(detail::normalize(q, false)); plan p = make_plan(n);
    std::string s = p.full ? "full scan" : std::to_string(p.parts.size()) + " stretch(es):";
    for (const auto &x : p.parts) s += " " + std::string(x.col ? "col " + std::to_string(x.col) : "rows") + "[" + std::to_string(x.b) + "," + std::to_string(x.e) + ")";
    return s + (p.exact ? ", exact" : ", rows tested");
  }
  const run &sorted_run() const { return run_; }
  size_t buffered() const { return st_->buf_live; }

private:
  std::unique_ptr<detail::arena> ar_; bool ro_ = false;
  detail::state *st_ = nullptr;
  run run_;
  std::unordered_map<std::string, uint64_t> bufpos_; // live buffered rows: their bytes -> record offset (rebuilt when a file is opened)

  void init() {
    st_ = (detail::state *)ar_->root();
    if (!st_) {
      if (ro_) throw std::runtime_error("ctree: an empty file cannot be opened read-only");
      st_ = ar_->mapped() ? (detail::state *)ar_->alloc(sizeof(detail::state)) : new detail::state;
      memset((void *)st_, 0, sizeof(detail::state)); memcpy(st_->magic, "CTREE003", 8);
      ar_->set_root(st_);
    } else if (memcmp(st_->magic, "CTREE003", 8)) throw std::runtime_error("ctree: the file holds something else");
    run_.bind(st_->run);
    for_records([&](uint64_t at, detail::row_at r) { bufpos_.emplace(std::string(r.whole()), at); });
  }
  void writable() const { if (ro_) throw std::runtime_error("ctree: the table was opened read-only"); }
  uint64_t dead_bytes() const { return 8 * ((run_.size() + 63) / 64 + 1); }
  bool dead(uint64_t i) const { return st_->ndead && (st_->dead[i / 64] >> (i % 64) & 1); }
  template <class F> void for_records(F &&f) const {
    for (uint64_t at = 0; at < st_->buf_used;) {
      uint32_t live; memcpy(&live, st_->buf + at, 4); detail::row_at r{st_->buf + at + 4};
      if (live) f(at, r);
      at += 4 + r.bytes();
    }
  }
  template <class F> void for_buffer(F &&f) const { if (st_->buf_live) for_records([&](uint64_t, detail::row_at r) { f(r); }); }
  void grow_buffer(uint64_t need) {
    uint64_t cap = std::max<uint64_t>({uint64_t(1) << 16, 2 * st_->buf_cap, st_->buf_used + need});
    char *b = ar_->alloc(cap); if (st_->buf_used) memcpy(b, st_->buf, st_->buf_used);
    char *old = st_->buf; uint64_t oldcap = st_->buf_cap;
    st_->buf = b; st_->buf_cap = cap; ar_->free(old, oldcap);
  }
  // Replace the run with these rows (sorted, no duplicates; they may point into the old run and the buffer), and empty the buffer.
  void rebuild(const std::vector<detail::row_at> &rows) {
    uint64_t bytes, rowoff_at, nc; std::vector<uint64_t> off; run::layout(rows, bytes, off, rowoff_at, nc);
    char *b = ar_->alloc(bytes); run::write(b, rows, bytes, off, rowoff_at, nc);
    char *old = st_->run; uint64_t oldbytes = st_->run_bytes; char *olddead = (char *)st_->dead; uint64_t olddb = dead_bytes();
    st_->run = b; st_->run_bytes = bytes; run_.bind(b);
    uint64_t db = dead_bytes(); st_->dead = (uint64_t *)ar_->alloc(db); memset(st_->dead, 0, db); st_->ndead = 0;
    st_->buf_used = 0; st_->buf_live = 0; bufpos_.clear();
    ar_->free(old, oldbytes); ar_->free(olddead, olddb);
  }
  int cmp_prefix(uint64_t i, const std::vector<std::string_view> &e) const {
    detail::row_at r = run_.row(i);
    for (size_t c = 0; c < e.size(); ++c) { int k = r.key(c).compare(e[c]); if (k) return k; }
    return 0;
  }
  bool find(detail::row_at e, uint64_t &at) const {
    uint64_t a = 0, b = run_.size();
    while (a < b) {
      uint64_t h = a + (b - a) / 2; int k = detail::cmp_rows(run_.row(h), e);
      if (k == 0) { at = h; return true; }
      if (k < 0) a = h + 1; else b = h;
    }
    return false;
  }

  struct part { size_t col = 0; uint64_t b = 0, e = 0; }; // col 0: rows [b,e) of the run; col c: entries [b,e) of column c's list
  struct plan { bool full = false, exact = false; std::vector<part> parts; uint64_t cost() const { uint64_t s = 0; for (auto &p : parts) s += p.e - p.b; return s; } };

  // Rows [b,e) whose columns 0..k-1 equal eq and whose column k lies in r (r may be null: no condition on column k).
  part prefix_part(const std::vector<std::string_view> &eq, const expr *r) const {
    auto lower = [&](std::vector<std::string_view> probe, bool strict) { // first row with prefix > probe (strict) or >= probe
      uint64_t a = 0, b = run_.size();
      while (a < b) { uint64_t h = a + (b - a) / 2; int k = cmp_prefix(h, probe); if (k < 0 || (strict && k == 0)) a = h + 1; else b = h; }
      return a;
    };
    std::vector<std::string_view> lo = eq, hi = eq; bool lo_strict = false, hi_strict = true;
    if (r) { lo.push_back(r->lo); lo_strict = !r->lo_in; hi.push_back(r->hi); hi_strict = r->hi_in; }
    part p; p.col = 0; p.b = lower(lo, lo_strict); p.e = std::max(p.b, lower(hi, hi_strict)); return p;
  }
  part column_part(const expr &r) const {
    const uint32_t *l = run_.index(r.col); uint64_t n = run_.index_size(r.col);
    auto lower = [&](std::string_view v, bool strict) {
      uint64_t a = 0, b = n;
      while (a < b) { uint64_t h = a + (b - a) / 2; int k = run_.key(l[h], r.col).compare(v); if (k < 0 || (strict && k == 0)) a = h + 1; else b = h; }
      return a;
    };
    part p; p.col = r.col; p.b = lower(r.lo, !r.lo_in); p.e = std::max(p.b, lower(r.hi, r.hi_in)); return p;
  }
  plan make_plan(const expr &n) const {
    plan p;
    switch (n.kind) {
    case expr::TRUE_: p.full = p.exact = true; return p;
    case expr::FALSE_: p.exact = true; return p;
    case expr::RANGE: {
      if (n.col == 0) p.parts.push_back(prefix_part({}, &n)); else if (n.col < run_.ncols()) p.parts.push_back(column_part(n));
      p.exact = true; return p;
    }
    case expr::OR: {
      p.exact = true;
      for (const auto &s : n.sub) {
        plan q = make_plan(s); if (q.full) { plan f; f.full = true; f.exact = false; return f; }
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
      if (used) { best.full = false; best.parts.push_back(prefix_part(eq, last)); best.exact = used == n.sub.size(); }
      for (const auto &s : n.sub) {
        if (s.kind == expr::RANGE && s.col == 0) continue;
        plan q; if (s.kind == expr::RANGE) { if (s.col >= run_.ncols()) { q.exact = true; } else q.parts.push_back(column_part(s)); }
        else if (s.kind == expr::OR) q = make_plan(s); else continue;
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
