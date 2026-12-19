# ctree: specification and implementation

ctree ("Claude tree") is a table of rows in which every column is indexed. It is meant to do everything dtree (`qtl::store`)
does for our full-text search, at the speed of a plain sorted index. Everything is in one header, `ctree/ctree.h`, about 600
lines of C++17. A table can live in memory, or in a file through `questrel::shared_memory_allocator` (`qtl/shared_memory_allocator.h`).

## 1. What it holds

- A **set of rows.** Each distinct row is kept once; dtree's searches also return each row once.
- **A row** is a vector of values of any length. A missing column is null, and trailing nulls are dropped, so `{a}` and `{a, null}`
  are the same row.
- **A value** is one of three kinds:
  - null;
  - a number, given as an int64 or a double and compared as the exact mathematical value, so 3 == 3.0 and 2^62+1 > 2^62;
  - text (any bytes).

  A whole number within int64 comes back as int64, so 3.0 comes back as 3. NaN is refused.

## 2. What it answers

- **Comparisons:** `==`, `!=`, `<`, `<=`, `>`, `>=` and `starts_with` between a column and a value, combined with AND, OR and NOT.
- **Three-valued logic,** as in SQL:
  - a comparison is unknown when the column is null, when the literal is null, or when one side is a number and the other text;
  - NOT of unknown is unknown;
  - a search returns only the rows for which the query is true.
- **A search** hands each matching row to a callback, which may stop the search. `count()` counts the matches. `contains()` tests one
  row. `explain()` says how a query will be answered.
- **Changes:** `insert`, `erase` and `bulk_load` at any time.

```cpp
ctree::table t("posts.ctree");                      // opened if it exists, made if not; ctree::table() is in memory
t.insert({"window", 1234});                          // false if the row is already there
ctree::col w(0), rec(1);
t.search((w >= "win" && w < "wio") || rec == 7, [](const ctree::table::row_ref &r) {
  std::string_view word = r.text(0); int64_t n = std::get<int64_t>(r[1]); /* ... */ });
size_t n = t.count(ctree::starts_with(w, "win") && !(rec < 100));
```

## 3. Storage

### Keys

Every value is stored as an order-preserving byte key, so every comparison is a memcmp.

| Kind | Key |
|---|---|
| null | the empty key |
| number | tag `0x20`, then D, the largest double not above the number, sign-flipped big-endian with its trailing zero bytes dropped (1 to 8 bytes); an int64 that no double holds (beyond 2^53) adds what is left over, 1 to 2047, as 2 bytes after all 8 bytes of D |
| text | tag `0x40`, then the bytes |

So nulls sort first, then all numbers, then all text. Every key of one kind lies in `[tag, tag+1)`.

A number key is 2 to 11 bytes: 12345 is `20 c0 c8 1c 80` (5 bytes), 0 is `20 80`, 0.5 is `20 bf e0`. Dropping trailing zeros keeps the
order, because where two keys first differ and one has run out, the shorter one had zeros there. Taking D at or below the number, never
above it, means the remainder only ever raises it: D < (D, r) < the next double. So an int64 and a double still compare as the
numbers they are. (The first version took the nearest double and a signed 8-byte remainder, 17 bytes for every number.)

### The row layout

The run and the insert buffer store rows the same way:
- short form, when n < 128 and the keys total under 256 bytes: `u8 n`, `u8 end[n]` (the ends of the keys), the keys;
- long form otherwise: the byte `0x80`, `u32 n`, `u32 end[n]`, the keys;
- no padding in either.

A posting row (a word and a record number) has 3 header bytes; the first version had 12 plus padding. Column c is found in one step
in both forms. (A varint header, the same size, was tried first: walking it on every row made searches about 50% slower.) A row
has one form only, decided by its keys, so equal rows have equal bytes.

### The sorted run

The sorted run is one block, read in place.
- **Header:** `"CTREE004"`, nrows, ncols, bytes, and where each section starts.
- **Row offsets:** `u64 rowoff[nrows+1]`.
- **Rows:** in lexicographic order of their keys, column by column.
- **One list per column c ≥ 1:** `u32` row numbers of the rows whose column c is not null, sorted by (key, row number).
  Column 0 needs no list, because it is the run's own order.

There are no pointers inside the run, only offsets from its start.

### Other blocks

- **Deleted rows:** one bit per row of the run, set by `erase` until the next merge.
- **The insert buffer:** records of `u32 live` followed by a row, appended. On opening, a hash map of the live buffered rows is
  rebuilt in memory; it is used to refuse duplicates.
- **The state record:** "CTREE003", plus a pointer and a size for each block above. In a file, it is the allocator's root.

### In a file

Every block is allocated with `shared_memory_allocator<char>`, which maps the file at the same address in every process.
- Opening a table maps the file and reads nothing.
- Every change is written into the file as it happens.
- The allocator's `close()` fsyncs the file when the table is destroyed.
- `table(path, true)` maps the file privately and refuses changes.

## 4. How a search runs

1. **Normal form.** NOT is pushed down by De Morgan. Each comparison becomes one or two ranges of one column, each inside one kind
   of value:
   - `== v` becomes `[v, v]`;
   - `< v` becomes `[kind start, v)`;
   - `!= v` becomes `[kind start, v)` OR `(v, kind end)`;
   - `starts_with p` becomes `[p, the next key after every key that starts with p)`.

   A negated range becomes its complement within its kind. This is exact under three-valued logic: a null, or a value of the
   other kind, is outside both a range and its complement, so it stays "not true" either way. After this step only RANGE, AND,
   OR, TRUE and FALSE remain, and only "true" matters. A comparison with a null literal becomes FALSE whether negated or not.
2. **Simplify.** TRUE is dropped from an AND and FALSE from an OR, and nested ANDs and ORs are flattened. Ranges on the same
   column within an AND are intersected, so `w >= "win" && w < "wio"` becomes one range. An empty range, or two kinds required
   of one column, becomes FALSE.
3. **Plan.** Each possible way into the rows is costed exactly, by binary searches, and the cheapest is taken:
   - **The leading prefix:** equalities on columns 0, 1, …, k-1 and then a range on column k. This is one stretch of the run,
     found by two binary searches; with only a column-0 condition it is our index's lookup.
   - **One column's range:** two binary searches in that column's list.
   - **An OR:** the union of its children's ways in, if every child has one.
   - **A full scan,** when nothing else applies, for example a query that is only a NOT of an OR spanning everything.
4. **Execute.**
   - When the chosen way in is the whole query (marked "exact"), its rows are returned without a test.
   - Otherwise each candidate row is tested once against the whole normalized query.
   - The ways in of an OR are merged and deduplicated by row number.
   - Deleted rows are skipped.
   - The insert buffer is then scanned and tested.
5. **count()** of an exact single stretch is the stretch's length, with no reading, when nothing is deleted or buffered.

## 5. Changes

- **insert:**
  - If the row is in the run and marked deleted, the mark is cleared.
  - If it is in the run or in the buffer, the insert is refused.
  - Otherwise the row is appended to the buffer.
  - When the buffer holds more than max(4096, rows/16) rows, it is merged. That is amortized O(log n) work per insert.
- **erase:** sets the row's deleted bit in the run, or marks its buffer record dead.
- **merge:**
  1. Sorts the buffer and merges it with the live rows of the run, as views into the old blocks.
  2. Lays out and writes a new run block, builds the column lists inside it, and allocates a new zeroed deleted-row bitmap.
  3. Empties the buffer, then frees the old run and bitmap.
- **bulk_load:** the same as merge, for many rows at once (sort, unique, build).

## 6. Compared with dtree

| | dtree | ctree |
|---|---|---|
| Rows | vectors of lex::scalar | vectors of null, number or text |
| Queries | AND, OR, NOT of comparisons, three-valued | the same, plus starts_with |
| Columns that prune | the columns split on, in the order split | every column, each by binary search |
| Prefix queries | pinned paths | equalities on leading columns plus a range, one stretch |
| Equal or range query on column 0 | descend the tree, then read leaves | two binary searches, then a contiguous stretch |
| Splits | learned from queries (split_leaf) | none needed: the run and the lists are fully sorted |
| Duplicates | removed while searching | refused on insert |
| Mapped file | shared_memory_allocator: the map, vertices, vectors and strings are made in the file, one allocation each | shared_memory_allocator: a few large blocks (run, bitmap, buffer, state); opening maps them |
| Inserts | into a leaf, any time | into a buffer, merged in batches |

dtree can hold intervals as row values and grows its splits from samples of past queries. ctree does neither: its values are
points, and its indexes are complete from the start.

## 7. Status and results

- **Correctness:** `ctree/ctreetest.cpp` checks ctree against a brute-force reference that shares no code with it (values compared
  as long double and bytes, three-valued logic, a std::map of rows). It uses random rows of up to 4 columns (and keys of 200 and 300 bytes, so rows take the long form), with nulls, ints near
  2^53, 2^60 and the int64 limits, doubles including -0.0 and 1e300, and text with 0x00 and 0xff bytes. It runs random queries of
  depth 3 over all seven operators with AND, OR and NOT, while doing inserts, erases, merges and bulk loads; in file mode the table
  is also closed and reopened, some of the time read-only.
  - Key order and round trip: 200,000 random pairs of chosen values, and 1,000,000 pairs of random int64s and doubles of every
    size (ints against doubles, equal values among them), 0 wrong.
  - Tables: 300 rounds × 3 seeds in memory and 300 × 3 in a file (90,000 queries each way), 0 wrong; shorter runs on
    other seeds, 0 wrong.
- **Speed:** our full-text search on 100,000 records (2,722,059 rows of (word, record)), the same 15 queries as the dtree tests,
  pinned to nuc13's P-cores, nuc13 at load 20 (so timings vary by about 30% from run to run), four runs. All answers are the same as
  our index's.

  | | Index lookups, 15 queries |
  |---|---|
  | our index (mkidx, compressed postings) | 0.42 to 0.54 ms |
  | ctree, in memory, compact keys (18 Dec, evening) | 1.2 to 1.7 ms |
  | ctree, in memory, first version | 1.5 to 2.0 ms |
  | ctree, mapped file, first pass after opening, compact / first version | 2.3 to 2.6 / 3.4 to 3.6 ms |
  | ctree, mapped file, repeat, compact / first version | 1.7 to 1.8 / 2.0 to 2.1 ms |
  | dtree speed5, sorted leaves, record numbers as 7-digit text read in place (same load) | 13.7 to 15.7 ms |
  | dtree speed5, sorted leaves, record numbers as plain text, as before (same load) | 20 to 25 ms |
  | dtree before the speed work | 747 ms |

  - Opening the 135 MB file: 0.04 to 0.05 ms.
  - Building with bulk_load: 4.0 to 5.2 s, of which encoding takes 0.6 to 0.8 s (1.0 s with 17-byte number keys).
  - Memory while building: +420 MB, against +707 MB with the first version's keys and rows.
  - Reading every row back from the file matched our index: 2,722,059 rows, identical.
  - A posting row is now about 15 bytes (3 header bytes, the word, a 5-byte record number) plus its 8-byte offset, against about
    36 + 8 in the first version. Per returned row, a word lookup costs about 6 ns (ctree/ctlook.cpp); our index decodes a posting
    in about 1 ns. What is left is the per-row work (the callback and decoding the number), not memory traffic: the first compact
    version read half the bytes and was 50% slower, because it walked a varint header on every row.
## 8. Building

```
g++ -O2 -std=c++17 -iquote qtl -o ctreetest ctree/ctreetest.cpp     # -iquote, not -I: qtl's own headers must not hide the standard ones
./ctreetest 300 11 /tmp file                                   # rounds, seed, directory for the table file, "file" or in memory
```

## 9. Plan

1. Done: the class, the randomized test and the full-text benchmark (`ctree/ctfts.cpp`, which needs our search code, srch.inc, to
   build).
2. Next, if wanted:
   - done 18 Dec: the compact number key (2 to 11 bytes, 5 for a record number) and the 3-byte row header;
   - u32 row offsets when a run is under 4 GB (8 bytes a row now);
   - a batch read for exact stretches: hand the caller a run of rows at once instead of one callback per row;
   - a column-0 directory: each distinct column-0 key stored once, with its run of rows, as our index's word list does;
   - multi-column ordering of results (return rows ordered by any column without sorting, from that column's list);
   - a crash-safe merge: write the new run, then switch the root's pointers in one store, and keep the old blocks until then;
   - merging in the background with readers on the old run;
   - more than 2^32 rows per run (u64 row numbers);
   - joins, using the column lists as sorted inputs to a merge join.
