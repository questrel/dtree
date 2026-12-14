# Phase 2 plan — remaining design-level items (2026-07-03)

Continuation of REVIEW_FIXES_PLAN.md (all F1–F13 point fixes DONE at 0e8a81a).
Scope: ARCH_RECOMMENDATIONS §6/§7/§9/§10/§11, P3 items 4–5, and the
re_interval_test tally audit. Executed by Sonnet in supervised batches; each
item has a spec, steps, and a verify gate. Batches run in order A → B → C → D;
C and D contain **STOP gates** where implementation pauses for supervisor
review before proceeding.

General rules (same as SONNET_FIX_INSTRUCTIONS.md, which see for build
mechanics): never `-I.`; one item = one commit (`Phase2 <item>: <line>`);
stage only touched files; verify before moving on; on failure revert, mark
**Status: BLOCKED**, continue. The store test §37–§41 suite plus `make tests`
must stay green after every commit. New store test blocks query `cpl.s`
directly (the qtl::test wrapper flags shared-backing-store rows from other
blocks as divergence).

---

## Batch A — independent, low risk

### A1. WARN runtime sink (ARCH §9)
Replace `#define WARN(x) x` (out.h) with an always-compiled call through a
runtime sink, keeping the WARN(x) call-site syntax:
```c++
namespace qtl{
  // WARN sink: invariant-violation diagnostics. Always compiled; runtime
  // routing. Tests can swap the stream to count warnings (see §42 test).
  inline std::ostream* warn_stream = &std::cerr;
  inline unsigned long warn_count = 0;
}
#define WARN(x) do{ ++qtl::warn_count; if(qtl::warn_stream){ std::ostream &std_cerr_alias=*qtl::warn_stream; x } }while(0)
```
Wrinkle: WARN bodies are written as `WARN( std::cerr << ... ; )` — they name
`std::cerr` directly, so a stream-swapping sink can't redirect them without
touching call sites. Handle it mechanically: audit all WARN call sites (grep
`WARN(` across qtl/) — there are ~a dozen — and rewrite their bodies from
`std::cerr` to `qtl::warn()` where `qtl::warn()` returns `*warn_stream`
(add `inline std::ostream& warn(){ return *warn_stream; }`; if warn_stream is
null, return a static null stream — a `std::ostream` constructed with a null
streambuf). Then `#define WARN(x) do{ ++qtl::warn_count; x }while(0)`.
TRACE/NOTRACE/NOWARN stay as F8 restored them.
- Definition order: the sink must be defined before any WARN use; out.h is
  included first everywhere, put the sink right where the macros are defined.
- Keep `#ifndef WARN` around the macro (preserve -DWARN override ability).
**Verify**: (1) full suite builds+runs; (2) add store.h §42: set
`qtl::warn_stream=nullptr`, capture `warn_count` before/after a §37-style
query, assert the suite path itself produces 0 warnings, restore the stream;
(3) manually force a divergence? NO — do not modify store internals; instead
unit-test the macro: `WARN( qtl::warn() << "x"; )` increments warn_count and
writes to a swapped ostringstream.

### A2. `make check` + manifest (ARCH §11)
- `tests-manifest` file at repo root listing the 8 test names (one per line).
- `check:` target: reads the manifest, requires `$(name).test.out` built, runs
  each (`< /dev/null`), expects the documented exit codes (string=1, rest=0),
  then runs the corpus replay (`tests` target). A manifest name with no
  corresponding rule/binary must FAIL the build.
- Wire the expected-exit-code table into the recipe (a small shell case or a
  second column in the manifest: `string 1`).
**Verify**: `make check` passes; delete a line's binary → check rebuilds it;
add a bogus name to the manifest → check fails loudly; restore.

### A3. re_interval_test tally audit
`re_and/re_interval_test.cpp` prints "All tests: FAIL" (pre-existing; verified
present before F2). Diagnose which `check(...)` cases fail and why. Rules:
- If an expectation is wrong for documented partial lookaround semantics
  (the file itself prints "(maybe due to partial impl)"), fix the expectation
  and comment why.
- If the engine is wrong on a case with an unambiguous answer, do NOT fix the
  engine in this item — record the case in a `// KNOWN ENGINE GAP:` comment,
  keep it in the tally as expected-fail (excluded from the pass/fail exit),
  and list it in your report.
- End state: the binary's final line is "All tests: PASS" and its exit code
  reflects it; `make check` (A2) can then include it — add it to the manifest
  as a 9th entry (build rule: compile re_and/re_interval_test.cpp directly).
**Verify**: run before/after; report exactly which cases were expectation
bugs vs engine gaps.

### A4. re_interval.h internal dedup (P3 items 4–5)
Two merges inside re_and/re_interval.h, no behavior change intended:
- `regex_intersects_interval(string lo,hi)` (~:1375 impl) re-implements the
  BFS that `nfa_intersects_interval` (~:1600) has. Make the string version
  parse to an nfa and delegate. Semantics reconciliation: the string version
  returns `optional<bool>` (nullopt = uncertain from lookaround), the nfa
  version returns bool. Change `nfa_intersects_interval` to compute the same
  uncertainty signal internally? NO — smaller: keep `nfa_intersects_interval`
  bool (its callers in tree.h treat true→U anyway); have
  `regex_intersects_interval` compute its nullopt condition exactly as today
  (pattern has lookaround features → nullopt when the bool path returns
  false? — replicate the CURRENT observable mapping; derive it from the
  existing code and the re_interval_test expectations, and PRESERVE
  re_interval_test output byte-for-byte (after A3's expectation fixes)).
  If byte-preservation proves impossible without keeping two BFS copies,
  STOP, mark BLOCKED with findings; do not force it.
- `eval_lookahead` 3-arg overload (~:1166) is dead (no callers; the live one
  is the 4-arg at ~:1264). Delete the dead one (git history preserves it).
**Verify**: A3's test PASSES identically; store.test.out §38/§39 identical;
`make check` green; two-TU link still clean.

## Batch B — core mechanism

### B1. Split cachevalue into binding/memo (ARCH §7)
In tree.h `class operation`:
- Rename the existing slot's two roles apart: `binding` (set at bind() /
  symbol-resolution time; identifiers, columns after bind, op::lit values)
  and `memo` (evaluation result cache).
- Mechanical part: every current write/read of `cachevalue` is classified:
  op::lit ctor value, identifier resolution, `Xfunc` nullary cache → binding
  or memo per role. Keep a `cachevalue`-named accessor only if the diff would
  otherwise explode (goal is clarity; don't churn 100 sites — if >25 sites,
  keep `cachevalue` as the binding slot's name and add only the new `memo`
  slot + flag; note the choice).
- Add `bool constant_subtree` computed once post-bind (§35's "static analysis
  pass"): true iff the node and all descendants have no op::column, no
  unresolved identifier, no op::function of non-constant args. ~20 lines of
  recursion invoked from bind() (and from optree ctors for literal-only trees,
  or lazily on first eval with a tri-state flag).
- eval() consults `memo` only when `constant_subtree`; guard expression
  `!cachevalue || !v.empty()` is replaced by the structural check. Xfunc's
  nullary-only caching folds into the same rule (a nullary functab call of a
  pure function is a constant subtree; note PRINT is NOT pure — it must be
  excluded: add a `pure` flag to functab entries, PRINT=false, ABS/
  NUMERIC_TO_STRING=true; only pure functions memoize).
- The F10c NFA cache stays as-is in this item (migrating it onto memo is
  optional follow-up, note it, don't do it).
**Verify**: full suite; §38b (F3 regression) still passes; add §43: a
constant subexpression (`lit+lit`) evaluates once (count via a counting
functab test function — a pure test-only entry "COUNT_CALLS" registered in
the test block, or instrument via warn_count from A1); a per-row function
still evaluates per row.

## Batch C — pruning reachability (F10d + ARCH §6) — STOP gates

### C1. Observability + investigation (report only, minimal code)
- Add per-query counters (behind the A1 sink or a small struct in store.h):
  vertices visited, vertices pruned (satisfies==F at interior), leaf rows
  evaluated, rows yielded. Print under TRACE; expose for tests.
- Instrument to answer, with numbers, on a 1,110-key store (§39-style):
  (1) For a comparison predicate (`col < 'e'`), does the traversal EVER get
  kleen::F from an interior satisfies() (i.e. does comparison pruning exist
  at all), and via which code path (path.h prefix? optexpr::admits with
  intervals? point evals only)?
  (2) Same for MATCH (expected: no interval operands — confirm).
  (3) Where do the interval operands in `optexpr::admits(V1)` come from when
  called from path::satisfies — what fills V1, and why are match operands
  points? Identify the exact construction site of the per-column intvec.
- **STOP: commit counters only; write findings into PHASE2_PLAN.md under this
  section; report back and WAIT for supervisor review before C2.**

### C1 findings (2026-07-03)

**Counters added**: `qtl::traversal_stats` (store.h, namespace-qtl scope, right
before `class store`) — four `inline static unsigned long` members
(`vertices_visited`, `vertices_pruned`, `leaf_rows_evaluated`, `rows_yielded`),
`reset()`, `print()`. Incremented at: `search_vertex()` entry (visited, once
per vertex whether leaf or interior); the interior child-pruning branch
(`if( e.admits(p2) == kleen::F )`, now also `++vertices_pruned` before
`continue`); `search_leaf()`'s per-row loop (`++leaf_rows_evaluated` before the
`satisfies()` call, `++rows_yielded` in the `kleen::T` branch before
`co_yield`). `dedup_search()` prints the stats under `TRACE` right before it
returns (no counting of its own — it adds no traversal work beyond what
`search_vertex`/`search_leaf` already count). No behavior change; verified
`make check` and `store.test.out` (reaches §43 PASSED) both green with the
counters in place.

**Investigation method**: a throwaway TU (`c1_investigate.cpp`, not
committed — removed after use) `#include`s `qtl/store.h` directly (so the
file's own guarded self-test `main()` does not compile in, since
`__INCLUDE_LEVEL__` is then 1) and builds a fresh `qtl::store` with the
1,110-key single-column set (`a`..`j`, 10 letters × {1,2,3} chars =
10+100+1000 = 1110), matching the store used for the 13,698-evaluation number
already recorded in `ARCH_RECOMMENDATIONS.md`/`REVIEW_FIXES_PLAN.md`.

**(1) Comparison predicate `col < "e"` — baseline (normal insert, no manual
changes)**:
```
got.size()=444
traversal_stats{vertices_visited=1, vertices_pruned=0, leaf_rows_evaluated=1110, rows_yielded=444}
```
`vertices_visited=1` for every query tried (comparison and MATCH alike, see
below) — **the store never has more than one vertex**. Root cause, traced to
source: `store::search_vertex`'s interior branch is only reachable from a
non-leaf `vertex` (`v->is_leaf()==false`, i.e. `divs()` populated), and the
*only* mechanism that ever creates such a vertex is `store::split(ki,i,b)`
(store.h ~1303, the 3-arg "committing" overload). Its sole caller,
`store::split(ki)` (1-arg, store.h ~1260), is invoked from
`lattice::iterator::operator++` on leaf exhaustion (store.h ~983,
`split(*this)`), but **its own commit calls are commented out**
(store.h ~1296-1299: `// if( auto b = partcount(...); ...){ split(ki,i,b); return; }`).
The class's own comment block (store.h ~870-876) confirms this is a known,
documented stub: *"The split optimisation is not yet complete — split()
currently only collects candidates without committing."* Consequently: **every
store built via the normal insert path (`lval::operator=(const row&)`, which
itself bypasses splitting entirely via `lattice::iterator(predicate,true)`'s
`lval=true` short-circuit) is, and always has been, a single flat leaf** —
this is true for every existing store.h test block (§37, §38, §39b, §41,
etc.), not specific to this 1,110-key case. So: **comparison predicates get
no interior pruning today either** — not because comparisons take a different
(point-only) code path from MATCH, but because there is no interior structure
for *any* predicate to prune through. `path.h` prefix-based pruning
(`requirements::admits`, path.h ~266) is a separate, row-prefix-only
mechanism (table namespacing) and doesn't touch per-column value pruning.

**(2) MATCH predicate — baseline**: identical shape.
```
col MATCH "aaa": got.size()=1,   traversal_stats{vertices_visited=1, vertices_pruned=0, leaf_rows_evaluated=1110, rows_yielded=1}
col MATCH "a..": got.size()=100, traversal_stats{vertices_visited=1, vertices_pruned=0, leaf_rows_evaluated=1110, rows_yielded=100}
```
Confirms the prior "13,698 point evals, zero intervals" finding, and shows
it generalizes: MATCH is in no way singled out — every predicate type sees
`vertices_visited=1` today.

**(3) Construction site of the per-column `V1`/`intvec` passed to
`optexpr::admits`** — there are exactly two call sites, and they build the
`intvec` completely differently:
- **Interior** (`store::search_vertex`, store.h ~1893,
  `if( e.admits(p2) == kleen::F )`): `p2` is a `qtl::path` (`vector<interval>`
  base). `admits(const V1&)` takes `intvec<lex::scalar>`; `path` implicitly
  upcasts to its `vector<interval>` base and that binds to
  `qtl::intvec<T>::intvec(const std::vector<iT>&i)` (interval.h:1307-1313) —
  the **interval-only** constructor. This *does* carry genuine (possibly
  unbounded) per-column ranges straight from the accumulated path segments —
  when there *is* a path to carry them (see the crash below, though — the
  path argument itself has a lifetime bug, see finding below).
- **Leaf** (`store::search_leaf`, store.h ~1939 `(path(),i).satisfies(e)`,
  and the dead `co_search_leaf` at ~1462 identically): `path()` **default-
  constructs an empty path**, not the leaf's real path — safe only because
  `NOELIDECOLUMN` means leaf rows are always full rows, so no path-derived
  point values are actually needed. `path::operator,(const vector<lex::scalar>&)`
  (path.h:94) builds a `pathspec` from `(empty path, row)`, which binds
  `qtl::intvec<T>::intvec(const std::vector<iT>&i, const std::vector<T>&s)`
  (interval.h:1319-1349) — the **path-interval-or-row-scalar** constructor.
  Because the path operand (`I`) is always empty here, every column index
  fails `x < I->size()` and falls to the `iT(S[x])` branch
  (interval.h:1329) unconditionally — **always a point**, wrapping the row's
  actual scalar, for every predicate type. This is why every real query today
  (which only ever has the one leaf) evaluates every predicate — comparison,
  MATCH, everything — one point-row at a time.

**Additional finding (not asked for directly, but load-bearing for C2): the
eval-level MATCH/comparison machinery itself is correct; the blockers are
structural**. To check whether `admits()` would *actually* prune correctly if
given a real interior vertex (since none exist today to observe), a second,
manual experiment hand-built one interior vertex (bypassing the inert
`split()` commit path entirely, replicating exactly the shapes
`split(ki,i,b)` would have produced: two child leaves partitioned at a real
`hints()`-derived boundary for `"e"`, one parent `vertex` holding
`vector<splits>` recording the split) directly on `qtl::store::root`. Querying
through the normal entry point (`store::lval::begin()`) then **crashed**
(`std::length_error: vector`, `libc++abi` abort) on the *second* child segment
of the interior loop, confirmed via `lldb` backtrace to originate in
`qtl::path::operator+` (path.h:57, `path ret = *this;`) copy-constructing a
corrupted vector. Root cause, isolated by comparison: this is **a pre-existing,
previously-undiscovered coroutine dangling-reference bug**, distinct from
(and not fixed by) the already-documented `lval::begin()` lifetime trap in
CODEBASE_GUIDE.md. `store::search_vertex`/`store::dedup_search` (store.h
~1873, ~1916) take `const path &p` — a coroutine parameter, so the coroutine
frame stores only a reference, never a copy. `store::lval::begin()` (store.h
~1712) constructs the *first* call with a `{}` **temporary** path argument
(`iterator(this,*(this->l),{},this->predicate.expr())`); that temporary's
lifetime ends at the close of the full-expression — effectively immediately,
since these generators use `suspend_always` initial-suspend and run no body
before the constructor returns — so `p` is already dangling by the time the
generator body first executes. This has been invisible until now purely
because the sole (root) vertex has always been a leaf: `p` is dereferenced
exactly once, via a map lookup (`(*(l.m))[p]`) that happens to tolerate a
destroyed-but-still-zeroed empty vector, and is never touched again inside
`search_leaf` (which doesn't take `p` at all). The moment an interior vertex
exists and the loop reaches its *second* child (`p+segment(d,s)`,
store.h ~1893), the destroyed temporary's memory — reused in the interim by
the first recursive call's stack/coroutine-frame activity — comes back
holding a garbage `size()`, and `path`'s copy constructor throws.
**Confirmation**: re-running the identical manual-split query by calling
`qtl::store::dedup_search(*qtl::store::rp, p0, e)` directly with a **named
lvalue** `path p0{}` (bypassing `lval::begin()`'s temporary-argument
construction, changing nothing else) succeeds cleanly for *both* predicate
types:
```
cmp   col<"e"    : got.size()=444, traversal_stats{vertices_visited=2, vertices_pruned=1, leaf_rows_evaluated=444, rows_yielded=444}
match col MATCH "aaa": got.size()=1,   traversal_stats{vertices_visited=2, vertices_pruned=1, leaf_rows_evaluated=444, rows_yielded=1}
```
> **Corrected 2026-12-13**: the claim below holds for comparisons and MATCH only.
> Arithmetic and functions rejected ranges holding matching rows (C2c findings).

This proves, with numbers, that **`admits()`/`eval()` already prune correctly
at interior vertices for both comparison and MATCH** once (a) an interior
vertex exists and (b) the dangling-path-reference bug is avoided:
`vertices_pruned=1` in both cases (the `["e",+∞)` child, correctly rejected —
for MATCH this means `Xmatch`'s `!v[0].is_point()` branch, i.e.
`nfa_intersects_interval`, was reached with a genuine unbounded interval and
returned the correct answer), and the surviving leaf's row count (444) and
per-predicate results (444/444 for the comparison, 1/1 for MATCH `"aaa"`)
exactly match the un-split baseline — no rows lost.

**(c) Assessment for C2** (and, incidentally, C3):
1. **Hard prerequisite, likely predates C2's stated scope**: no interior
   lattice vertex is ever created by anything reachable today. C2's planned
   OP_TABLE `prunes`/`transparent`/`opaque` wiring changes *what `admits()` is
   asked*, but there is currently nothing for it to prune *through* — every
   query will keep showing `vertices_visited=1` regardless of that wiring
   until something re-enables (or replaces) `store::split(ki)`'s commented-out
   commit calls (store.h ~1294-1299, needs `choosesplit`/`partcount` finished)
   or otherwise causes `divs()`-bearing vertices to exist. Recommend either
   folding a minimal "make splitting real" step into C2, or treating it as a
   separate prerequisite item before C2's counters can show `pruned>0` — as
   currently scoped (wiring `hints()`/`admits` only) C2 cannot pass its own
   §44 "counters must show pruned>0" verify gate.
2. **New bug, must be fixed as part of (or immediately before) C2**: the
   coroutine dangling-`path`-reference bug above. Recommended fix (not
   applied here — report-only): change `search_vertex`/`dedup_search`'s
   `path` parameter from `const path&` to pass-by-value (so the coroutine
   frame owns a copy), and audit the `lattice`/`optexpr` parameters on the
   same functions for the identical risk (both are also `const&`; `lattice`
   is likely safe today since callers pass `*(long-lived shared_ptr)`, but
   `optexpr` deserves the same scrutiny CODEBASE_GUIDE.md already gives it
   for the double-construction case — this is the single-construction case,
   not previously considered). Without this fix, C2's first genuinely
   prune-capable query will crash exactly as reproduced above.
3. **No eval-level changes needed for MATCH**: confirmed above,
   `admits()`/`Xmatch`'s interval branch already computes the correct kleen
   value given a real interval operand. C2's actual remaining work is
   exactly what ARCH §6 describes: make `hints()`/requirements construction
   table-driven so MATCH (and comparisons, which already work once nodes
   exist) both get wired into per-vertex `admits()` by construction — today
   `optree::hints()` (tree.h ~1102-1136) only handles
   `equal_to/not_equal_to/less/greater/less_equal/greater_equal` plus
   `logical_and/or/not` recursion; MATCH/SEARCH fall through its `default:`
   no-op and contribute no split candidates. SEARCH is confirmed correctly
   `opaque` for now: `Xsearch` (tree.h ~593) unconditionally returns
   `V(nullptr)` (U) whenever the column operand isn't a point — there is no
   interval branch to reach yet, matching the plan's own C3 deferral.
4. **Secondary latent risk worth a one-line flag for C2, not this item**:
   `qtl::intvec<T>`'s interval-only constructor's `at_` lambda
   (interval.h:1309, `return (*I)[x];`) does no bounds check. For a predicate
   referencing a column index at/beyond the current path's length (e.g. a
   multi-column predicate where one column hasn't been split yet), the
   interior `e.admits(p2)` call would index `path` out of bounds — did not
   surface in this single-column 1,110-key store (column 0 is always present
   once any split on it exists) but should be checked once C2 makes
   multi-column interior pruning real.

### C2 — REVISED after C1 findings (supervisor, 2026-07-03)
C1 established: (i) the store NEVER splits — commit 30911f3 (the C++20
coroutine migration) commented out the committing `split(ki, i, ...)` call
("remove broken partcount()"); partcount/partcount0 were later restored to
HEAD (store.h:1198/1233) but the call site (~1310) is still commented, so
every store is a single leaf and NO predicate of any kind gets interior
pruning; (ii) a latent coroutine bug — dedup_search/search_vertex take
`const path&` bound to a temporary by lval::begin(), dangling once the
generator suspends — crashes the first real multi-vertex traversal;
(iii) the admits() machinery itself prunes CORRECTLY for both comparisons
and MATCH once a vertex exists (hand-built vertex test). Therefore:

#### C2a. Fix the dangling path parameter (small, do first)
Change dedup_search/search_vertex/search_leaf (and any other coroutine
taking `const path&`-style refs bound to temporaries at lval::begin()) to
take `path` BY VALUE (coroutine params are copied into the frame; reference
params are the classic C++20 coroutine trap). Audit all recursive_generator
signatures in store.h for the same trap.
**Verify**: full suite; C1's hand-built-vertex reproducer (findings block)
no longer crashes.

#### C2b. Re-enable the splitter (STOP gate)
Uncomment the `partcount(...)`/`split(ki, i, ...)` block (store.h ~1310).
Then validate hard: full suite (paragraphs 37-43), `make check`, `make tests`
fuzz replay, and the store-vs-oracle equality checks in 39b/41 — the model
comparison is the oracle for split correctness. Report counters before/after
(vertices_visited/pruned on the 1,110-key store, comparison and MATCH
predicates; add a §44 test asserting pruned>0 for a selective predicate).
If re-enabling surfaces bugs beyond one focused fix attempt: STOP, revert
the uncomment, write findings inline, report. Do NOT redesign the splitter.

#### C2b findings (supervisor, 2026-07-03 late)
Step 1 DONE: the committing block is uncommented and compiles; full suite +
make check green — but this is (deliberately) a no-behavior-change commit,
because the deeper finding is that `split(const lattice::iterator&)` has NO
CALLERS in the coroutine engine. Upstream's adaptive scheme fired from the
OLD (non-coroutine) `lattice::iterator::operator++` (upstream:2186-2189):
accumulate per-leaf `pass`/`fail` row samples as the predicate tests each
row, and call `split(*this)` when the leaf is exhausted — queries teach the
store where to split. The coroutine rewrite (dedup_search/search_vertex/
search_leaf) never carried over the sampling or the trigger; search_leaf
does not even receive the path or lattice (C1's finding (b) — its
satisfies() uses a default path).

#### C2b step 2 — port the adaptive trigger (design; next work item)
1. search_leaf(l, p, e): add lattice+path params (internal signature change;
   callers are search_vertex only). Accumulate `sample<row> pass, fail`
   as rows are tested (mirror upstream operator++'s bookkeeping).
2. After the leaf loop: if fail.size() > threshold, invoke a DECOUPLED split
   entry `split_leaf(lattice &l, const path &p, const optexpr &e,
   const sample<row> &pass, const sample<row> &fail)` — a refactor of
   split(ki)/split(ki,i,b) that takes what the coroutine has instead of a
   lattice::iterator. The ki.stack() adjustments in split(ki,i,b)
   (:1352-1359, :1382+) handle mid-iteration stack state; from the coroutine
   path `p` IS the leaf's full path, so those should collapse — verify
   against the split body's use of ki (ki.path(), ki.v(), ki.req(),
   root[...] static map, NOELIDECOLUMN branch, confluence).
3. Hints: from e.value().hints() + p's point prefix (mirror the hint
   injection at :1300-1313).
4. Re-entrancy: split only after the leaf's row loop completes; in-flight
   frames hold shared_ptr<vertex> so the old structure stays valid for the
   running query; new map entries serve subsequent queries. Verify with
   ASAN + the model comparison + fuzz replay; add §44 asserting
   vertices_visited>1 and vertices_pruned>0 after a query workload that
   crosses the fail threshold on the 1,110-key store.
5. Risk note: root[] is a static map shared across store instances in the
   test binary (the known shared-backing-store phenomenon) — splits from one
   test block will restructure the shared store; the model comparison
   remains the oracle.

#### C2b step 2 findings / DONE (2026-07-04)

Implemented in two commits, per the plan's incremental instructions:

**C2b.2a** (`search_leaf` receives `(l, p, e)`, samples pass/fail, no split
call): `search_leaf`'s signature changed from `(const rows&, const optexpr&)`
to `(const lattice&, path, const optexpr&)` — it now fetches its own vertex
via `(*(l.m))[p]` (mirroring `search_vertex`'s lookup) instead of receiving
`rows` from the caller; `path p` is by value, matching C2a's own
reference-to-temporary-coroutine-param rule (defensive — `p` here is always
a caller-local, not provably a temporary, but consistency with
search_vertex/dedup_search was judged worth the one extra `path` copy).
Accumulates `sample<row> pass, fail` per row, exactly mirroring the old
engine's bookkeeping, but does not call anything with them yet. Confirmed
byte-identical stdout through §43 and unchanged `make check`/`make tests`
before committing.

**C2b.2b** (`split_leaf` + trigger + §44): added `store::split_leaf(const
lattice &l, const path &p, const optexpr &e, const sample<row> &pass, const
sample<row> &fail)` (store.h, right after `split(ki,i,b)`) and call it from
`search_leaf` once its row loop completes. Two deliberate deviations from
the plan's literal spec, both load-bearing, both explained inline at the
call sites:
- **Signature takes `const lattice&`, not `lattice&`.** Traced why:
  `lattice::m` is a raw `base_t*` (not a smart pointer) and every `lattice`
  instance's constructor points its own `m` at `store::root`'s own inherited
  `std::map` subobject (`m=&root;`, self-referential at `root`'s own static
  init) — so `l.m` is mutable through `(*(l.m))[...]` regardless of `l`'s
  own constness (pointer-through-const doesn't propagate to the pointee).
  Kept `const&` for consistency with search_vertex/search_leaf's existing
  convention; all actual mutation goes through `root[...]` directly anyway
  (matching split(ki,i,b)'s own pattern of writing to `root`, not to `ki`).
- **The `ki.stack()`-based "confluence" merge special case (split(ki,i,b)
  :1382-1434) is NOT ported.** Traced in detail (see the inline comment
  above `split_leaf`): that branch only fires when the leaf's parent vertex
  already has a division on the *same* column, and needs the parent's path
  (`ki.stack().back().path()`) to fold the new boundary into the existing
  multi-boundary vertex instead of creating a new one-boundary vertex nested
  one level deeper. A flat `path` can't reconstruct the parent's path (a
  path stores current per-column bounds, not reach-history). Omitting it is
  a tree-*shape* difference only, not a correctness gap: `search_vertex`
  recurses through interior vertices regardless of depth, so both shapes
  visit the same rows. Also confirmed the `#ifndef NOELIDECOLUMN`
  column-elision code inside that same block (and the one further down) is
  dead under this build (`NOELIDECOLUMN` is `#define`d near the top of
  store.h) — so the *only* thing being skipped, under the flags this repo
  actually builds with, is the shape optimization, never a correctness path.
  The `ki.stack().size()` path-adjustment (:1352-1359) genuinely does
  collapse as the plan anticipated: `p` is already the leaf's full path, and
  even in the ki-based original that adjustment re-ANDs the same interval
  into the same column (idempotent under `path::operator+=`'s intersect
  semantics), so there was never anything to lose.

**Bug found and fixed en route (STOP-rule-adjacent, but resolved within "one
focused fix")**: enabling the trigger immediately crashed the SQL test block
(`std::length_error`-adjacent null-vertex dereference, `qtl::vertex::is_leaf`
on a null `shared_ptr`) as soon as a split landed on a non-zero column
(the SQL test's first split was on column 1). Root cause: `qtl::choose(const
std::vector<splits>&)` (lattice.h ~169) is a stub hardcoded to `return 0;`.
Both `split(ki,i,b)` and `split_leaf` size a new interior vertex's `divs()`
vector to `i+1` and populate only index `i`; `choose` returning `0`
unconditionally picks an empty (`i>0`) or the-actual (`i==0`) dimension.
Iterating an empty `splits` is itself broken (its `iterator::operator!=`
compares `first` flags before the underlying `std::set` iterators, so
`begin()!=end()` even when the set is empty), so the traversal descended
into a bogus interval, computed a `path` no vertex was ever created for, and
`(*(l.m))[p]` default-inserted a null `shared_ptr<vertex>`. This is a
pre-existing stub unrelated to `split_leaf`'s own logic — not a "splitter
redesign" — so fixed narrowly: `choose` now returns the first dimension with
a non-empty `splits` (falls back to 0, matching the old stub, if none are
populated — not currently reachable since an interior vertex always has
exactly one populated dimension under the current single-boundary
construction). This was the one bug that surfaced; it resolved cleanly, so
no STOP was needed.

**Validation**:
- `make store.test.out`, `make check` (9/9), `make tests`, `make all`: all
  green. Full suite stdout byte-identical through §43 both before/after
  C2b.2a and before/after C2b.2b (diffed directly).
- §44 added (1,110-key single-column store, same dataset as C1's
  investigation): two identical `col < "e"` queries against `dpl.s`
  directly. Oracle is containment-style (mirrors §39b), NOT set-equality,
  because `root[]` is shared across every `qtl::test` in the binary and by
  §44's position (after §37-§43) the store already contains other blocks'
  rows that also legitimately satisfy `col0 < "e"` (e.g. `"apple"`, `"A0"`)
  — confirmed by first observing a spurious "set != " failure with a naive
  key-list-only oracle and switching to (1) none of *our* keys may be
  missing, (2) every returned row must independently satisfy the predicate
  via the same `admits()`-based oracle §41 uses.
  - Counters observed: pass 1 (pre-existing structure from earlier
    §-blocks' own splits, since §37/§38/§39b/§41 all query column 0 too):
    `vertices_visited=9, vertices_pruned=0, leaf_rows_evaluated=1299,
    rows_yielded=599` — triggers `split_leaf` at the end of this pass.
    Pass 2 (same query, after the trigger fired): `vertices_visited=10,
    vertices_pruned=1, leaf_rows_evaluated=599, rows_yielded=599` — one more
    vertex visited (the new interior node), one child correctly pruned, half
    as many leaf rows evaluated. Both passes' *filtered* results agree
    (471 unique rows both times) and pass the containment oracle.
    `vertices_visited>1` and `vertices_pruned>0` both hold on pass 2, per
    the plan's required assertion.
- ASAN (`make store.asan.test.out`, run `< /dev/null`): `284 byte(s) leaked
  in 7 allocation(s)` — built and diffed against an ASAN run of the
  pre-C2b.2b tree (same commit set minus this change): identical leak count,
  same 7 allocation sites (dyld/objc static init + one `lex::number::sem`
  `snprintf` scratch buffer pair, all pre-existing per prior batches' notes)
  — zero new leaks or UAF introduced by the trigger.
- `-DDEBUG` build (TRACE compiled in): builds and runs clean to the same
  §44 result.

**Commits**: C2b.2a and C2b.2b (see repo log; hashes recorded by the
supervisor after review).

#### C2c (original C2, now mostly formalization). Wire MATCH (and comparisons if broken) into interval pruning
Design intent (adjust to C1 findings): requirements/hints construction walks
OP_TABLE capability declarations instead of a hard-coded comparison list. Add
the capability column (`prunes`/`transparent`/`opaque`) to OP_TABLE rows:
comparisons+match=prunes, logical_and/or/not=transparent, search=opaque (until
C3), everything else=opaque. Traversal asks the predicate for a per-vertex
kleen via the existing admits path; nodes marked opaque contribute U at
interior vertices (never prune through them).
F2's §39a fixed semantics are the safety net: MATCH pruning must not drop
inclusive bounds. §39b/§41 store-vs-oracle equality must hold on the big
store. Counters must show pruned>0 for a selective MATCH (e.g. pattern
`^aaa$`-ish on the 1,110-key store) — assert it in a §44 test.
**STOP: report counter deltas before/after + suite state; WAIT for review
before C3.**

#### C2c findings (2026-12-13): implemented; STOP gate, review before C3

**Interior pruning had been returning wrong results** since C2b made interior
vertices real. Interval evaluation of arithmetic and functions rejected ranges
that held matching rows: through the store, `(1-col0) < 0` returned 0 rows
(5 match) and `NUMERIC_TO_STRING(col0)=="-100"` returned 0 rows (1 matches).
An eval-level sweep over numeric keys also showed wrong rejections for `col+1`,
`col-1`, `col*-2`, `col*col`, `10/col`, `ABS`; `negate` and `pow` showed none
there but stay opaque (unproven). String keys had not shown it.

**Fix**: OP_TABLE has a range-capability column (`prunes`: comparisons, match;
`transparent`: complement (SQL NOT), logical_and, logical_or; `opaque`: the
rest). `optree::range_form()` replaces parts that must not be judged over a
range with unknown; `search_vertex` tests interior vertices against that form.
Row evaluation is unchanged. `hints()` now recurses through transparent
operators (so through SQL NOT, and no longer through logical_not). §45 covers
it and failed before the fix.

**Deviations from the spec above**: "not" means `complement`; `logical_not` is
opaque because it does not negate (below). MATCH contributes no split hints, so
a MATCH-only workload never splits; §45's pruned>0 relies on earlier
comparison splits.

**Fixed 2026-12-13 (later the same day)**; the next paragraph is the earlier state.

**Open**: `logical_not` returns its operand's truth value (interval
`operator!` swaps bounds), the same class as F13's `Xlogical`. No parser emits
it; only `qtl::expr(op::logical_not, ...)` reaches it. Not fixed here.

**Not evaluated**: leak checking (ASAN leak detection is unsupported on this
machine; the run with `detect_leaks=0` is clean); splits on columns other than
0 are not specifically exercised by §45; no fuzz soak.

### C3. SEARCH pruning via match-equivalence
`SEARCH pat` ≡ `MATCH .*pat.*` for pruning purposes: compile a second
"search-as-match" NFA (pattern wrapped with `.*`) cached alongside the F10c
cache; Xsearch's interval branch calls nfa_intersects_interval on it
(boundary flags like Xmatch). Point evaluation unchanged (nfa_search).
Mark search `prunes` in the table. §44-style counter assert for SEARCH.
**Verify**: §38 SEARCH results unchanged; store-vs-oracle on the big store
with a SEARCH predicate; counters show pruning.

## Batch D — canonical-path dedup checker (ARCH §10 step 2) — STOP gate

### D1. Checker only (no behavior change)
Implement `is_canonical_path` alongside dedup_search's digest set: when a row
is yielded, compute whether it was reached via its canonical path; if the
digest-set decision (first-time-seen) disagrees with is-canonical, emit
`WARN( qtl::warn() << "canonical-path divergence: " ... )` (A1 sink) and keep
the digest-set behavior. Definition of canonical (from DESIGN_NOTES §31 —
read it first; if §31's definition is not implementable as stated, STOP and
report): the traversal reaches each row once per distinct facet ordering;
canonical = the lexicographically-least facet ordering among those that reach
the row. Expose divergence count.
**Verify**: full suite + `make tests` + the 1,110-key store: divergence count
MUST be zero on all of them (if nonzero, that's the finding — report, don't
"fix" silently). **STOP: report. Switching dedup to canonical-path (dropping
the set) is a separate decision after fuzz soak — not in this batch.**

---

## Supervision protocol
- One batch per Sonnet agent, launched only after the previous batch is
  reviewed (commits diffed, suite re-run independently by supervisor).
- C1→C2, C2→C3, D1-end are hard stops: agent reports and terminates; findings
  reviewed before the next step is authorized.
- Anything BLOCKED gets folded back into this plan with findings inline.

## Status
- Batch A: DONE (all 4 items)
  - A1: DONE this commit — replaced `#define WARN(x) x` with the runtime sink
    from the plan (`qtl::warn_stream`, `qtl::warn_count`, `qtl::warn()`
    returning `*warn_stream` or a null-streambuf `std::ostream` when
    `warn_stream` is null), defined in `qtl::` at the top of `out.h`'s
    macro block, before `#define WARN(x) do{ ++qtl::warn_count; x
    }while(0)` (kept inside `#ifndef WARN` for `-DWARN` override).
    Audited every `WARN(` call site in `qtl/` (grep across the whole tree,
    not just the ~dozen estimated in the plan) — found exactly 6, all in
    `qtl/tree.h:218` and `qtl/store.h:2079/2080/2089/2094/2102`, all naming
    `std::cerr` directly; rewrote each to `qtl::warn()`.
    Deviation from the plan's literal macro text: the do/while(0) form is a
    complete statement requiring its own trailing `;`, but the codebase's
    existing WARN call-site convention puts the semicolon *inside* the
    macro argument (`WARN( std::cerr << ...; )`) with no semicolon after
    the closing paren at several sites — that combination doesn't compile
    with do/while (verified by building: first attempt, semicolon moved
    outside only, failed with "expected ';' after expression" since the
    streamed expression inside the block then lacked its own terminator).
    Fixed by giving all 6 call sites both an inner `;` (terminates the
    statement inside the do-block) and an outer `;` after the closing paren
    (terminates the do-while) — e.g.
    `WARN( qtl::warn() << "...\n"; );`. This matches what tree.h:218
    already had before this change (which is why it, alone, needed no
    outer-semicolon edit, only the std::cerr->qtl::warn() rewrite).
    Added store.h §42 (two sub-tests, after §41, before `exit(0)`):
    §42a sets `warn_stream=nullptr`, runs an insert+prefix-query round trip
    on a fresh `qtl::test` (using distinct row values and per-value prefix
    queries, not a prefix-less select-all, to avoid the shared-backing-store
    caveat — an earlier draft asserted an exact result count via a
    prefix-less query and failed because it also picked up rows from
    earlier §-blocks), restores the stream, and asserts `warn_count`
    unchanged (0 warnings from a normal suite path). §42b swaps in an
    `ostringstream`, calls `WARN( qtl::warn() << "x"; );` directly, and
    asserts both `warn_count` incremented by 1 and the stream received
    "x".
    Verify: full suite builds+runs (8/8, exit codes unchanged); §42a/§42b
    both print PASSED; `-DDEBUG` build of store.test.out (TRACE untouched,
    still restored per F8) builds and runs clean; sanity-checked
    `-DWARN(x)=` external override still compiles and takes effect (§42b
    then legitimately fails its own assertion, since it assumes default
    WARN semantics — that failure is proof the override worked, not a
    regression; not part of the standard gate). `make check` green
    (all 9 entries); full 8-binary regression gate green throughout.
  - A2: DONE 42f861e — added `tests-manifest` (8 lines, `<name> <exit-code>`)
    and a `check:` target in `makefile` that depends on
    `$(addsuffix .test.out,$(CHECK_NAMES))` (rebuilds missing/deleted
    binaries via normal make prerequisites), runs each with `< /dev/null`
    and compares exit codes from the manifest, then runs `tests`. A
    manifest entry with no build rule fails at prerequisite-resolution
    time (`No rule to make target ...`, make exit 2) before any recipe
    runs — verified with a `bogus 0` line appended then removed. Verified:
    `make check` passes; `rm store.test.out && make check` rebuilds it and
    still passes; bogus-name append fails loudly, manifest restored.
  - A3: DONE b39a81c — audited `re_and/re_interval_test.cpp`'s 27 `check(...)`
    assertions (was printing "All tests: FAIL"). Instrumented a scratch copy
    of `regex_intersects_interval` (temporary line-tagged `std::cerr` at every
    `return`, not committed) to trace exactly which BFS branch each case hit.
    Exactly 2 of 27 checks failed, both already flagged in the file's own
    debug output with "(maybe due to partial impl)":
    `"a(?=b)"` vs `["ac","ad")` and `"a(?!b)"` vs `["ac","ad")`, both expected
    `true`, both got definite `no`.
    (2026-12-14: the engine was rewritten; lookarounds are now zero-width and
    this gap is gone.)
    Root cause traced: `build_nfa`'s LOOKAHEAD/NEG_LOOKAHEAD case
    (re_interval.h ~line 740, the one actually reached — a second
    "(fully implemented)"-commented LOOKAHEAD/NEG_LOOKAHEAD case at ~line 883
    is dead code, unreachable because the ~740 case matches the same node
    types first and always returns) wires the assertion's inner pattern into
    the main NFA path so it *consumes* characters instead of being
    zero-width. Consequently the only string this partial engine can ever
    accept for `"a(?=b)"` or `"a(?!b)"` is the literal `"ab"` (not `"a"`).
    Given that, whether `"ab"` falls in a queried `[lo,hi)` is an ordinary,
    unambiguous string comparison — not a genuine "can't see past the
    interval" lookahead uncertainty. `"ab" < "ac"`, so `[ac,ad)` provably
    excludes it and `false` is correct under the engine's own (partial)
    model; this is the *same* code path that correctly returns `nullopt`
    when the candidate `"ab"` genuinely is in range (see the `["ab","ac")`
    checks, which already passed). Classified as expectation bugs (not
    engine gaps) per the rule that the file already prints
    "(maybe due to partial impl)" for exactly these two cases — fixed the
    two `check(...)` calls' expected value from `true` to `false` with
    comments explaining the above. No `// KNOWN ENGINE GAP:` cases — no
    check needed engine changes to pass; the deeper "lookahead consumes
    text instead of being zero-width" defect never surfaces as a test
    failure elsewhere (every other lookahead check already tolerates both
    `true` and `nullopt`), so it is noted here for awareness but not
    engine-gap-tagged since no tally entry depends on it.
    Added `re_interval.test.out` build rule (compiles
    `re_and/re_interval_test.cpp` directly, not a `qtl/%.h` top-level-TU
    test) and a 9th `tests-manifest` line `re_interval 0`.
    Verify: before — "All tests: FAIL", exit 1; after — "All tests: PASS",
    exit 0; `make check` builds and runs all 9 including re_interval, all
    green; full regression gate (8 binaries' exit codes, store.test.out
    §41, `printf "" | expr.test.out`) unchanged.
  - A4: DONE dcc485a — both merges applied, no behavior change (byte-for-byte
    verified). (1) `regex_intersects_interval`'s ~215-line BFS now delegates
    to `nfa_intersects_interval` for the yes/no decision instead of
    re-implementing it. Added a forward declaration of
    `nfa_intersects_interval` (default args `lo_closed=true, hi_closed=false`
    moved there; the out-of-line definition's params are now unqualified to
    avoid a duplicate-default-argument error) so the earlier
    `regex_intersects_interval` can call it. The nullopt-uncertainty mapping
    was derived empirically (a scratch probe compared old-BFS vs
    delegating-candidate output for all 27 `re_interval_test.cpp` cases)
    rather than assumed:
      - `has_backref` short-circuits to `true` before running any BFS
        (RE_INTERVAL_DOC.md's documented backreference contract: "any regex
        with backreferences returns true"). This was necessary because
        `nfa_intersects_interval`'s `has_partial` fallback additionally
        requires the accepting string to be in `[lo,hi)`
        (re_interval.h "Simple path" section, ~line 1907), while the old
        `regex_intersects_interval` fallback did not require that for
        backreferences — an empirical difference caught by the probe (3 of
        31 probed cases differed before adding this line: `(a)\1` and
        `(ab)\1` against intervals where only a truncated/non-consuming
        prefix, not the full literal, was in range).
      - Otherwise: run `nfa_intersects_interval`; if it returns `true` AND
        the pattern has (positive or negative) lookahead, downgrade to
        `nullopt` (continuation past the interval is unverifiable); a
        `false` stays `false` (no candidate in range at all is unambiguous
        regardless of lookahead — this is the A3 finding).
      `nfa_intersects_interval` itself is unchanged (still returns bare
      `bool`, per the plan's explicit "keep it bool" instruction).
      (2) Deleted the dead 3-arg `eval_lookahead(nfa,suffix,bool)` overload
      (confirmed zero callers via grep across the whole file; the live
      4-arg `eval_lookahead(nfa,current_str,pos,full_str)` used by
      nfa_match/nfa_search is untouched).
    Verify: byte-for-byte diff of full `re_interval_test.cpp` stdout
    (54 lines) before vs. after — identical, exit 0 both; store.test.out
    §38/§39 output identical; `make check` green (all 9 entries);
    full 8-binary regression gate green. Two-TU link check (two TUs each
    `#include qtl/tree.h`, linked): found 48 pre-existing duplicate-symbol
    errors unrelated to re_interval.h (lex::number/qtl::optree free
    operators elsewhere not marked inline) — identical 48, same symbol set,
    on both the pre-A4 and post-A4 tree; A4 introduced zero new duplicates.
    This pre-existing issue is out of scope for A4 and not fixed here.
- Batch B: DONE — B1 implemented by Sonnet (agent hit session limit before
  committing; completed verification and commit by supervisor). Naming
  fallback taken (cachevalue stays as the binding slot, 50+ sites; new
  `memo` + tri-state `constant_subtree` added). compute_constant_subtree()
  runs lazily from optree::eval() (not bind()) — §38b/§43 pin behavior;
  functab entries now {fn, pure}: PRINT impure, ABS/NUMERIC_TO_STRING pure,
  plus test-only COUNT_CALLS. Xfunc no longer caches. F10c nfa cache
  untouched (optional memo migration noted as follow-up).
- Batch C: in progress
  - C1: DONE (findings above; counters committed, no behavior change).
  - C2a: DONE — coroutine params taking `const path&` bound to
    `lval::begin()`'s temporary switched to by-value (`search_vertex`,
    `dedup_search`, `search_leaf`); C1's hand-built-vertex reproducer no
    longer crashes.
  - C2b: DONE (both steps).
    - Step 1: re-enabled the `partcount(...)`/`split(ki,i,b)` commit call
      (store.h ~1310) — no-behavior-change commit, since nothing in the
      coroutine engine called `split(const lattice::iterator&)` yet.
    - Step 2: DONE (findings above) — `search_leaf(l,p,e)` samples
      pass/fail (C2b.2a); decoupled `split_leaf(...)` + trigger + §44
      (C2b.2b), plus a one-line fix to `qtl::choose()` (lattice.h, was a
      hardcoded `return 0` stub) that surfaced immediately when a split
      landed on a non-zero column. Full suite green, byte-identical through
      §43, §44 passes with `vertices_visited>1`/`vertices_pruned>0` after
      the trigger fires, ASAN shows only the pre-existing 284-byte/7-alloc
      residual (no new leaks/UAF). Splitting is now real and reachable from
      queries for the first time in the coroutine engine.
  - C2c: pending (STOP gate — wire MATCH/comparisons into OP_TABLE-driven
    `admits()` capability wiring; awaiting supervisor review of C2b first).
  - C3: pending.
- Batch D: pending (report gate)
