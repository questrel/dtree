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

- **The change buffer:** records of `u32 kind` (1 insert, 2 erase) followed by a row, only ever appended. Each process that reads
  a commit applies its records to a view in memory: a deleted-row bitmap over the run and a hash map of the live buffered rows
  (used to refuse duplicates). A view is kept up to date by applying only the records added since, and rebuilt when the run changes.
- **Blocks waiting to be freed:** a list of (block, size, the first commit that no longer uses it), for blocks older readers may
  still be reading.
- **The meta block:** "CTREE005" and two commit records. A commit record holds the commit number, the run's epoch, and a pointer
  and a size for the run, the buffer (capacity, bytes used, records) and the waiting list, then a 64-bit checksum of all of it. In
  a file, the meta block is the allocator's root.

### In a file

Every block is allocated with `shared_memory_allocator<char>`, which maps the file at the same address in every process.
- Opening a table maps the file and reads nothing but the meta block.
- `table(path, true)` maps the file privately and refuses changes.
- Each handle takes a slot in `PATH-readers` (256 slots of 64 bytes), owned through an open-file-description lock on the slot's
  byte, so the kernel frees it when the process dies.

### Transactions and crashes

- **Nothing a commit points to changes.** A merge writes a new run and starts a new buffer; an insert or erase appends a record
  past the buffer's used bytes (or copies the buffer to a bigger block); a changed waiting list is written as a new block. So the
  state a commit names is never touched afterwards.
- **A commit** is one commit record, written to slot `seq % 2`, the slot the previous commit did not use. The table is the newer
  of the two records whose checksum holds. With `durability::full` (the default) the data is flushed (fdatasync) before the record
  is written and again after it, so the commit has reached the disk when `commit()` returns. With `durability::process` there is
  no flush: a killed process loses nothing committed, a power loss may lose the last commits but never leaves a damaged table.
- **A crash, of either kind,** leaves the last whole commit record. A record torn by the crash fails its checksum. Blocks a
  crashed transaction allocated, and the allocator's free lists (which live inside free blocks and in the allocator's header,
  written without care for crashes), are rebuilt at the start of every write transaction: under the write lock, the free lists
  become every region of the file less the blocks the newest commit names, split in halves as the allocator splits. Regions a
  crashed process added to the file are mapped (and given their bytes, if the file growth was lost) first.
- **One write transaction at a time** per file: `begin()` takes the allocator's file lock and keeps it until commit or rollback.
  A change made outside a transaction is a transaction of its own.
- **Readers take no lock.** A read pins the newest commit (in the handle's reader slot: the oldest commit it is reading), then
  checks that it is still the newest. A writer moves a block the new commit no longer uses to the waiting list, marked with the
  new commit's number, and frees it at a later commit only when no reader slot shows an older commit. `snap()` returns a snapshot
  fixed at one commit; it holds its pin until destroyed.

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

All changes go into the open write transaction (see 3, Transactions and crashes).
- **insert:**
  - If the row is in the run and erased, or not there at all, an insert record is appended to the buffer.
  - If it is live in the run or in the buffer, the insert is refused.
  - When the buffer holds more than max(4096, rows/16) records, it is merged. That is amortized O(log n) work per change.
- **erase:** appends an erase record, if the row is live.
- **merge:**
  1. Sorts the buffer's live rows and merges them with the live rows of the run, as views into the old blocks.
  2. Lays out and writes a new run block and builds the column lists inside it.
  3. Starts an empty buffer. The old run and buffer go to the waiting list when the transaction commits (or are freed at once if
     the transaction made them).
- **bulk_load:** the same as merge, for many rows at once (sort, unique, build).
- **commit / rollback:** see 3. A rollback frees every block the transaction made and returns the handle's view to the commit
  the transaction started from.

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
| Mapped file | shared_memory_allocator: the map, vertices, vectors and strings are made in the file, one allocation each | shared_memory_allocator: a few large blocks (run, change buffer, meta block); opening maps them |
| Inserts | into a leaf, any time | into a buffer, merged in batches |
| Transactions and crashes | none; a crash during a change can damage the file | atomic commits, crash-safe (process kill or power loss), readers in other processes with snapshots |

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
  - Transactions (19 Dec, `cttx.sh` on nuc13): ctreetest now runs a third of its rounds as one transaction (a third of those rolled
    back, the reference restored) and holds a snapshot across a quarter of them. 300 rounds × 3 seeds in memory, in a file with
    durability::full and in a file with durability::process: about 95,000 queries each way, about 300 transactions (about 110
    rolled back), about 215 snapshots (5,200 snapshot queries), 0 wrong.
- **Crashes** (`ctree/ctcrash.cpp`; after each crash the table is opened, checked, changed in five transactions with merges,
  closed, opened and checked again):
  - kill: a child changing the table in random transactions (single changes, bulk loads, merges, rollbacks) is killed with
    SIGKILL at a random moment. 500 crashes: 427 tables were the last commit, 73 the commit under way, 0 wrong.
  - power: the file the next process opens is the last flushed image plus, for each 512-byte sector written since, the new or
    the old bytes at random, and the old or new file length. 500 crashes (236 at a flush, before or after it; 264 between
    changes): 418 last commit, 82 the commit under way, 0 wrong.
  - readers: 4 reader processes (two read-only) took 2,896 snapshots and 2,896 searches while a writer made 3,696 commits
    (1,245 with a merge) in 60 s: 0 snapshots changed or held duplicates, 0 were not a committed state. One process was paused
    by nuc13's load governor for 60 s during the run; a reader that stalls keeps every block retired after its commit, so 1,022
    blocks were waiting at the end and the file had grown to 2.1 GB; once the readers had left, 2 were waiting. The file never
    shrinks; its free space is reused.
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

  - With transactions (19 Dec, four runs each, same load): in memory 1.65 to 1.76 ms against 1.55 to 1.64 ms before; mapped
    file, first pass 2.27 to 2.51 ms against 2.54 to 2.71 ms, repeat 1.34 to 1.88 ms against 1.60 to 1.80 ms; all answers the
    same as our index's, and every row read back from the file identical. So no measurable cost to searches, within the noise.
  - Opening the 135 MB file: 0.04 to 0.05 ms; with transactions 0.23 to 0.29 ms (the reader slot: open, lock and map
    PATH-readers).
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
./ctreetest 300 11 /tmp file                                   # rounds, seed, directory for the table file, "file" or in memory ("file process": durability::process)
g++ -O2 -std=c++17 -iquote qtl -o ctcrash ctree/ctcrash.cpp
./ctcrash kill 500 21 /tmp; ./ctcrash power 500 22 /tmp; ./ctcrash readers 60 23 /tmp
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
   - done 19 Dec: transactions, crash safety (process kill and power loss) and readers in other processes (section 3);
   - merging in a background transaction (readers already stay on the old run until the commit);
   - more than 2^32 rows per run (u64 row numbers);
   - joins, using the column lists as sorted inputs to a merge join.
