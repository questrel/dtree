# Architectural Recommendations

*Note: The header-as-translation-unit test pattern (test code inside headers, compiled
only when the header is the top-level TU) is intentional and not discussed here.
Recommendations below are independent of that convention.*

---

## 1. Remove dead `lval` / `co_lval` code in `store.h`

**Priority: High — low risk, immediate payoff.**

**What exists:**
- `store::lval` (non-coroutine, ~line 2660): the original iterator-based query type.
  Uses `lattice::iterator` directly, no coroutines.
- `store::lval` (coroutine-based, ~line 2781): the active implementation. Uses
  `dedup_search` → `recursive_generator<row>`.
- `store::co_lval` (~line 3226): a second coroutine query type using member functions
  `co_search_vertex` / `co_search_leaf` that still contain `co_yield nested_gen`
  (now correct, but the whole class appears superseded).

Both the non-coroutine `lval` and `co_lval` appear to be dead — all active query paths
go through the coroutine `lval`. Their presence creates confusion about which path is
live and makes the file ~400 lines longer than necessary.

**Action:**
1. Confirm `co_lval` and the non-coroutine `lval` are unused (grep for construction
   sites and `using` aliases).
2. If confirmed dead, delete both. If either has tests that exercise it, migrate those
   tests to the coroutine `lval` first.
3. Also review `co_search_vertex` / `co_search_leaf` member functions inside `co_lval`:
   these duplicate the static `search_vertex` / `search_leaf` functions. Remove the
   member versions along with `co_lval`.

**Risk:** Low, provided the grep confirms no callers. The coroutine `lval` is the
implementation that passes all current tests.

---

## 2. Clean up unconditional `std::cerr` and `TRACE`/`NOTRACE` convention

**Priority: Medium — quality-of-life, catches real bugs (misdirected debug output).**

**Problems:**

(a) `cppcoro/recursive_generator.hpp` contains several always-on `std::cerr` calls
    that were left in from debugging sessions:
    - Line 142: `std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n";` inside
      `is_complete()`
    - Line 155: same pattern inside `pull()`
    - Line 244: constructor trace in `iterator`
    - Lines 300, 307, 317: `begin()` and `end()` traces
    These fire on every query iteration, polluting stderr unconditionally.

(b) There are a few raw `std::cerr` statements in `store.h` outside any macro
    (some wrapped in `/*TRACE*/` comments, some not), left from debugging sessions.

Note: `NOTRACE(x)` is intentional and correct — it is a per-statement "off switch"
that permanently silences one noisy trace call without deleting it. `TRACE(x)` →
`NOTRACE(x)` suppresses that specific output; reversing it re-enables it. This is
by design and should not be renamed or removed.

**Action:**
1. In `cppcoro/recursive_generator.hpp`: wrap the unconditional `std::cerr` calls
   (lines ~142, 155, 244, 300, 307, 317) in `TRACE()` or delete them. Since `cppcoro/`
   is third-party-derived, prefer `#ifdef CPPCORO_TRACE ... #endif`.
2. Audit `store.h` for bare `std::cerr` outside any macro; wrap in `TRACE()` or
   delete.

**Risk:** Low. Purely cosmetic — no logic changes.

---

## 3. Add `qtl/generator.h` — a single include point for the generator type

**Priority: Medium — needed before any further coroutine work or C++ standard changes.**

**Current state:**
`store.h` includes `qtl/std20_recursive_generator.hpp` directly (C++20 path).
The cppcoro path (`#include <cppcoro/recursive_generator.hpp>`) is present in some
files and the makefile previously had a cppcoro build target. The selection between
them is implicit and scattered.

**Proposed `qtl/generator.h`:**

```cpp
// qtl/generator.h
// Single include point for recursive_generator<T>.
// Select implementation based on C++ standard or explicit override.
#pragma once

#if defined(USE_CPPCORO_GENERATOR)
#  include <cppcoro/recursive_generator.hpp>
   using cppcoro::recursive_generator;
#elif __cplusplus >= 202002L
#  include "qtl/std20_recursive_generator.hpp"
   // recursive_generator<T> is defined in std20_recursive_generator.hpp
#else
#  error "recursive_generator requires C++20 or cppcoro"
#endif
```

Then `store.h` (and any future file using generators) includes `qtl/generator.h`
instead of either backend directly.

**Benefits:**
- The standard/backend selection is in one place.
- Adding a new generator backend (e.g. `std::generator` from C++23) requires one file
  change, not a grep-and-replace.
- Makes it explicit that `recursive_generator` is a library choice, not a built-in.

**Action:**
1. Create `qtl/generator.h` as above.
2. Replace `#include "qtl/std20_recursive_generator.hpp"` in `store.h` with
   `#include "qtl/generator.h"`.
3. Check other files that include either generator header and redirect them.

**Risk:** Very low — purely a forwarding header.

---

## 4. Split `store.h` into logical units

**Priority: Low-to-medium — high payoff but significant effort; best done when join
work motivates new files anyway.**

**Current state:**
`store.h` is ~3300 lines containing at least five separable concerns:

| Lines (approx) | Content |
|---|---|
| 274–392 | `row`, `rows`, row operators, `lex::scalar` helpers |
| 393–563 | `store::splits`, interval/boundary types for trie structure |
| 564–770 | `path`, `path::pathspec`, `path::segment` |
| 771–969 | `path::requirements`, predicate evaluation, `satisfies()` |
| 1480–2360 | `lattice`, `lattice::vertex`, `lattice::iterator` |
| 2660–3300 | `store`, `lval`, `search_vertex`, `dedup_search`, test code |

**Proposed split:**

```
qtl/row.h        — row, rows, row operators
qtl/path.h       — path, pathspec, segment, requirements, satisfies()
qtl/lattice.h    — lattice, vertex, kv, iterator
qtl/store.h      — store class, lval, search_vertex, dedup_search, test (thinner)
```

Each new header includes the ones it depends on. `store.h` becomes mostly the store
class and query layer.

**Benefits:**
- Easier to navigate and reason about each component.
- `path.h` and `lattice.h` can be included by join-related files without pulling in
  the entire store.
- Shorter files = faster mental model when debugging.

**Complication:**
The header-as-TU test pattern means each split header needs its own test block
(`#if __INCLUDE_LEVEL__ + ... < 1`) or the tests stay consolidated in `store.h`'s
test block (which includes the sub-headers). The latter is simpler: keep the test code
in `store.h` even after splitting the library code out.

**Recommended approach:**
Do the split incrementally, starting with `row.h` (most self-contained), then `path.h`,
then `lattice.h`. At each step, `store.h` simply gains `#include "qtl/row.h"` etc.
Tests remain in `store.h` until there's a reason to split them too.

**Risk:** Medium. Moving declarations across headers can expose missing includes and
circular dependencies. Do one header at a time, run `make all` after each.

---

## 5. Clarify `std20_recursive_generator.hpp` vs cppcoro status

**Priority: Low — documentation and hygiene.**

Now that `std20_recursive_generator.hpp` is complete and correct, the relationship
between it and `cppcoro/recursive_generator.hpp` should be documented explicitly.

**Action:**
1. Add a comment at the top of `std20_recursive_generator.hpp` stating it is the
   active implementation, replacing `cppcoro/recursive_generator.hpp` for C++20
   builds, and that the old file is retained for reference / C++17 fallback.
2. Add a comment at the top of `cppcoro/recursive_generator.hpp` noting it is the
   C++17/experimental-coroutines path, superseded by `std20_recursive_generator.hpp`
   in C++20 builds, and that the `std::cerr` traces in it are debug artifacts.
3. Keep `qtl/std20_recursive_generator.hpp.OLD` (the pre-rewrite version) as reference
   for now; can be deleted once the rewrite has been in use for a while.

---

*Sections 6–11 added 2026-07-03, expanding the architectural issues surfaced by
the branch code review (see REVIEW_FIXES_PLAN.md for the point fixes F1–F13;
these sections are the deeper mechanisms behind them). Status of the original
items: 3 and 4 are DONE (qtl/generator.h exists; store.h split into
path.h/lattice.h/row.h); 2 is superseded by section 9 below; item 5.3's advice
to keep the .OLD file is reversed by the review (P3-1: delete it).*

---

## 6. Per-operator pruning contract in OP_TABLE

**Priority: High — MATCH/SEARCH pruning is currently inert, and the failure is
invisible.**

**What exists:**
Vertex-level pruning flows through `requirements` → `path::satisfies()` →
`optexpr::admits(intvec)` → `operation::eval` with interval operands. But the
construction of `requirements` (via `hints()`) only harvests comparison-shaped
predicates, so newer operators never receive interval operands: instrumentation
(2026-07-03) showed 13,698 `op::match` evaluations over an 1,110-key store,
all with point operands. The Xmatch interval branch (tree.h:466-482) and its
`nfa_intersects_interval` call are dead code in every end-to-end query. Nothing
fails when pruning silently doesn't happen — results stay correct, just O(all
rows).

**Action:**
1. Add a pruning-capability column to the OP_TABLE X-macro: each operator
   declares `prunes` (has an interval-aware admits path), `transparent`
   (pruning decision delegates to operands — logical_and/or), or `opaque`
   (traversal must not prune through it; evaluate at leaves only).
2. Make `hints()` / requirements construction table-driven: walk OP_TABLE
   entries instead of the hard-coded comparison-op list, so an operator that
   declares `prunes` is wired into vertex-level `admits()` by construction.
   This is the actual fix for MATCH pruning being unreachable; do it together
   with F10d (SEARCH pruning), since both need the same wiring.
3. Add pruning observability: per-query counters (vertices visited / vertices
   pruned / leaf evaluations), reported under TRACE and asserted in tests
   ("this query must prune"). The store.h §39 tests guard pruning
   *correctness*; counters guard pruning *existence* — without them, the next
   inert-pruning regression is undetectable again.

**Risk:** Medium. Touching requirements construction affects every query;
land it behind the model-comparison (`qtl::test`) and fuzz-replay harness
(F12) so traversal changes are validated against the linear-scan oracle.
Prerequisite: F2 (boundary flags) must land first, or newly-reachable pruning
will start silently dropping inclusive-upper-bound rows — the §39a test pins
this.

---

## 7. Split `cachevalue` into `binding` and `memo`

**Priority: High — the current single slot already caused a wrong-results bug
(F3) and will again.**

**What exists:**
`operation::cachevalue` serves two unrelated roles: (a) resolved
identifier/symbol binding, set at bind time, never invalidated — legitimate;
(b) memoized evaluation result — only legal for operand-free (constant)
subtrees. The legality condition lives in a guard expression in `eval()`
(`!cachevalue || !v.empty()`), which is exactly what got "simplified" to
`!cachevalue` while Xfunc simultaneously started writing results, freezing
per-row function results (F3). DESIGN_NOTES §35 already states the safe-caching
condition ("restricted to nodes provably free of column references… requires a
static analysis pass"); the mechanism just doesn't encode it.

**Action:**
1. Two slots with distinct names and types: `binding` (what identifiers/columns
   resolve to) and `memo` (evaluation result).
2. Compute a `constant_subtree` flag once per tree (no column refs, no free
   identifiers anywhere below — the §35 "static analysis pass", ~20 lines of
   post-bind recursion) and let `eval()` consult `memo` only on nodes with the
   flag. No guard expression to get wrong; the invariant is structural.
3. The compiled-NFA cache for SEARCH/MATCH patterns (F10c) is then just a
   `memo` on the pattern operand — one mechanism instead of a bespoke static
   map at the call site.

**Risk:** Low-Medium. Mechanical rename plus one new flag; the regression test
from F3 (function-of-column over ≥2 rows) plus existing expr/sql tests cover
it.

---

## 8. Promote the regex engine out of `re_and/`; state the layering rule

**Priority: High for the ODR half (F9); Medium for the move.**

**What exists:**
`qtl/tree.h:13` includes `../re_and/re_interval.h` — a core library header
depends on a prototyping directory full of scratch tests and session logs, and
the included file defines ~15 non-inline free functions at namespace scope
(ODR violations for any multi-TU consumer; only the single-TU
header-as-test-driver build hides it).

**Action:**
1. Short term (F9): mark every non-template free-function definition `inline`.
2. Promote the engine to `qtl/re_nfa.h` in the same change that gives `struct
   nfa` ownership of its parse tree (F10b) — one review of the file instead of
   two. `re_and/` keeps its tests/prototypes, which include *from* qtl.
3. Write the dependency rule into CODEBASE_GUIDE.md: **qtl/ headers include
   only qtl/ and third-party; re_and/ (and any future scratch dir) is
   downstream of qtl/, never upstream.** One sentence; future sessions and
   subagents check it before repeating the inversion.

**Risk:** Low. Pure relocation plus inline keywords; the two-TU link test from
F9 is the acceptance check.

---

## 9. Diagnostics: always-compiled WARN with a runtime sink (supersedes item 2)

**Priority: High — the store/mirror divergence checks are the model-based
testing alarm, and they are currently compiled to nothing.**

**What exists:**
WARN/TRACE/NOTRACE are preprocessor text substitution. When some TRACE bodies
stopped compiling under C++20, the cheapest fix was defining all of them empty
(out.h:46-49) — which silently disabled the `srows != mrows` store/model
divergence diagnostics (store.h:2066-2089) and every other runtime warning.
Nothing failed. Macro-only diagnostics erode because uncompiled bodies bit-rot
invisibly and deleting the macro is always locally cheapest.

**Action:**
1. Separate the two concepts. TRACE = developer chatter, may remain a
   compile-time no-op by default (restore `-DDEBUG` gating per F8).
   WARN = invariant violation, must be **always compiled**: expand to a call
   through a small runtime sink (default `std::cerr`; settable to
   null / counter / abort).
2. Benefits to exploit once it exists: WARN bodies can never silently stop
   compiling (every build checks them); tests can set the sink to a counter
   and assert "no warnings fired" — turning the store/model mirror checks into
   a hard oracle for the fuzz replay instead of stderr noise nobody reads.
3. Audit the existing WARN sites: the store/mirror divergence ones are
   arguably `assert`-grade (if store and model disagree, continuing produces
   wrong results); promote those, keep WARN for recoverable oddities.
4. Keep a separate `DWARN` (compiled out in release) for hot-path checks where
   even an untaken branch matters — measured, not assumed.

**Risk:** Low. The sink is ~20 lines; call sites are already written. The only
subtlety is not reintroducing the C++20 incompatibilities — which is the
point: they become compile errors fixed once, not silent deletions.

---

## 10. Streaming vs. dedup: canonical-path as the invariant, staged migration

**Priority: Medium-High — the architecture currently pays for both halves:
coroutine streaming machinery *and* full result materialization.**

**What exists:**
The coroutine rewrite exists to stream results in bounded memory; the DAG
index requires dedup (multiple paths reach the same row); the current
implementation (`dedup_search`, store.h:1884, new on this branch) resolves the
tension with a per-query `std::set<qtl::row>` holding every distinct result
row — correct, but it defeats streaming for exactly the large results where
streaming matters. The designed answer — canonical-path traversal, DESIGN_NOTES
§31: yield a row only when reached via its canonical facet ordering — needs no
per-query state.

**Action (staged, each step shippable):**
1. Digest set (F11 short-term): store the lex-encoded row bytes (canonical by
   construction — memcmp-ordered encoding) in an `unordered_set<std::string>`
   instead of full `row` copies. Constant-factor relief, zero semantic risk.
2. Implement canonical-path as a **checker first**: traversal computes
   is-canonical-path per yielded row and WARNs (via the section-9 sink) when
   the digest-set decision and the canonical-path decision disagree. Run
   dual-mode under the restored fuzz replay (F12) until quiet. This is the
   `class model` pattern applied one level down.
3. Drop the set; canonical-path becomes the mechanism. Keep the checker
   available under a build flag for future traversal changes.
4. Until step 3 lands, DESIGN_NOTES should state honestly that streaming
   memory is bounded by distinct-result count, so nothing else gets built on
   an invariant that doesn't hold yet.

**Risk:** Step 1 low; steps 2-3 medium (traversal-order reasoning on the DAG)
— which is why the checker stage exists.

---

## 11. Make test-infrastructure erosion loud

**Priority: Medium — this is why several of the above stayed invisible.**

**What exists:**
The makefile rewrite silently dropped per-target header prerequisites (stale
test binaries "pass" after header edits), the `tests:`/`%.test.log`
fuzz-corpus replay rules, and the only tracked corpus seed. Nothing complained;
coverage narrowed to "the binaries still build".

**Action:**
1. `make check` as the single umbrella entry point: builds all test targets,
   runs them, replays the corpus. Habit (or a pre-push hook) runs only this.
2. Make missing sub-targets a failure, not a silent narrowing: `check` depends
   on a `tests-manifest` list; a rule deleted from the makefile while still in
   the manifest breaks `check` immediately.
3. Compiler-generated dependencies (`-MMD -MP` + `-include *.d`) instead of
   hand-maintained prerequisite lists — correctness of incremental builds
   stops depending on lists that rewrites delete (F12a).
4. The corpus replay belongs inside `check` so an unused corpus shows up as a
   dead prerequisite rather than a forgotten directory.

**Risk:** Low. Pure build machinery; F12 restores the pieces, this section
keeps them from disappearing again.

---

## Summary table

| # | What | Priority | Risk | Effort | Status |
|---|---|---|---|---|---|
| 1 | Remove dead lval/co_lval | High | Low | Small | open |
| 2 | Fix TRACE/NOTRACE, cppcoro cerr | Medium | Low | Small | superseded by 9 |
| 3 | Add qtl/generator.h | Medium | Low | Tiny | DONE |
| 4 | Split store.h | Low-Medium | Medium | Large | DONE (path.h/lattice.h/row.h) |
| 5 | Document std20 vs cppcoro status | Low | Low | Tiny | DONE (header comments) |
| 6 | Pruning contract in OP_TABLE + observability | High | Medium | Medium | MOSTLY DONE (Phase2 C1/C2a/C2b: counters live, splitting+pruning live; C2c table column implemented 2026-12-13; it also fixes wrong rejections by arithmetic/function predicates) |
| 7 | Split cachevalue into binding/memo | High | Low-Med | Small | DONE (Phase2 B1: memo + constant_subtree + functab pure flags) |
| 8 | Promote regex engine; layering rule | High/Med | Low | Small-Med | inline half DONE (F9); move to qtl/ still open |
| 9 | Always-compiled WARN with runtime sink | High | Low | Small | DONE (Phase2 A1: qtl::warn()/warn_count, §42 tests) |
| 10 | Canonical-path dedup, staged | Med-High | Med | Large | step 1 DONE (F11 digest set); checker (D1) open |
| 11 | make check + manifest + auto-deps | Medium | Low | Small | DONE (F12 + Phase2 A2: tests-manifest, check target) |

Sequencing: the Sonnet batches in SONNET_FIX_INSTRUCTIONS.md land the
down-payments (F8→9, F9→8, F11→10 step 1, F12→11). The two design efforts
needing dedicated sessions are 6 (with F10d, after F2) and 10 steps 2-3 (after
the F12 fuzz replay is back). 7 is a good immediate follow-on once F3 lands.
