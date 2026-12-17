# A dtree store in a memory-mapped file

A store can be built directly in a file, through `shared_memory_allocator.h`. Another process then maps that file and searches it at once: nothing is read, parsed or converted when it opens. Opening a store of 2.7 million rows took 0.08 ms on Linux; `save()`/`get()` took 7 to 10 s to load the same store.

## Use

```c++
#include "store.h"
qtl::store::create("words.map");      // from now on the store is built in words.map (any earlier file of that name is removed)
qtl::store db;
db[qtl::row()] = qtl::row{...};        // inserts, splits, and the splits that queries make, all go into the file
qtl::store::close();                   // everything is on disk

// another program:
qtl::store::open("words.map");         // read-only by default; open(f, false) to go on adding to it
qtl::store db;
for (auto r : db[expr]) ...
qtl::store::close();
```

Compile every file with `-fsized-deallocation`, and link `qtl/dtree_shm.cpp` once (it replaces the global `operator new` and `delete`). `mapped/build.sh` builds the test.

## Test

```
bash mapped/build.sh                   # CXXFLAGS="..." for extra flags, e.g. a Boost include
./mapped/mapped_test /tmp/dtree_test.map 20000
```

It builds a store of generated rows in one process, then opens the file read-only in a new process. It compares every query (==, <, >=, AND, OR) with a brute-force answer, twice, and checks that the queries left the file's bytes unchanged. It prints PASS or FAIL.

## How it works

- `dtree_shm.h`: while an `in_segment` object exists, this thread's `operator new` takes memory from the mapped file. The store's maps, vectors, sets and strings are ordinary std types and need no allocator arguments. `in_segment` is placed around every insert, split and new vertex in `store.h`. Temporary objects stay in ordinary memory: only the copy that is stored goes into the file.
- `std::shared_ptr<vertex>` is replaced by `qtl::counted_ptr<vertex>`. Its count lives beside the vertex and it has no virtual table pointer, so the file holds no address that changes from one run of the program to the next.
- The root map object itself lives in the file. `lattice::m` (and `rp->m`) point at it, and `split()` erases through `root.m`.
- `lex::string::view_()` assigns `_this` only when it has changed. Otherwise every read would write to the file's pages.
- The file starts with a magic string and the sizes of the store's types. A program with a different data layout refuses the file instead of misreading it.
- Read-only opening maps the file privately (copy on write). Leaf splits made by queries in a reader stay in that process; the file does not change.

## Changes to shared_memory_allocator.h

This is the corrected copy that is now the reference copy (Chris's `Unix/local/include`), plus a fallback for macOS:

- Each block's file offset is recorded. Without it, a file whose blocks were not allocated in order of size reopened with its contents scrambled.
- Blocks are mapped at exactly their saved address, or the open fails with a clear error. Before, a block could silently land at another address and every pointer into it was wrong. New files are placed in a fixed address range that is normally empty (0x200000000000 + a slot per file name).
  - On macOS, and Linux before 4.17, there is no `MAP_FIXED_NOREPLACE`. The saved address is then passed as a hint, and any other address is refused. This path was tested on Linux only, by forcing it.
- A small block can be cut from a freed block that has been used (this used to throw "mmap is not zeroed in middle").
- Blocks of 2 GB and more work (the size shifts used `int`).
- The smallest block is 16 bytes. `allocate(1)` used to underflow the index.
- `hold()` and `release()` keep the write lock over many allocations; each allocation otherwise costs two `fcntl` calls.
- New: read-only opening, `contains(p)`, and `close()`.
- The lock tracing to `std::cerr` is removed.
- Files made by the earlier header still open, and can be added to safely. Such a file is scrambled only if its blocks were allocated larger first, which the earlier header could not record.

## Limits

- The file holds absolute addresses: it can be opened only by a build with the same data layout, on the same kind of machine. In practice that means the same program, or one built from the same headers.
- One writer at a time.
- Files are large. Every row is a vector of strings, each with its own block rounded up to a power of 2. 2.7 million rows took 5.2 GB on disk, against 43 MB with `save()`.
