# Review fixes plan — cpp17-on-coro branch (2026-07-02)

Fix plan for the /code-review findings on `upstream/coro...cpp17-on-coro`
(all findings verifier-CONFIRMED). Ordered by priority; each item states the
defect, the fix, and how to verify.

*Companion documents: SONNET_FIX_INSTRUCTIONS.md assigns the delegation-safe
subset with build mechanics; ARCH_RECOMMENDATIONS.md §6–11 (added 2026-07-03)
are the deeper architectural mechanisms behind these point fixes — read §6
before F10d, §7 after F3, §10 before F11 long-term.*

---

## P0 — wrong results / crashes / broken features

### F1. recursive_generator swallows exceptions via std::terminate
`qtl/std20_recursive_generator.hpp:31` — `unhandled_exception() noexcept { std::terminate(); }`.
The archived cppcoro implementation stored `std::current_exception()` and rethrew
into the consumer (`m_exception` at cppcoro.ARCHIVE/recursive_generator.hpp:54,
rethrow at :136 plus `throw_if_exception` in `await_resume`/`operator++`/`begin`).

**Fix** (mirror cppcoro semantics):
- Add `std::exception_ptr m_exception = nullptr;` to `promise_type`.
- `unhandled_exception() { m_exception = std::current_exception(); }` (drop `noexcept`-terminate).
- Add `throw_if_exception()` to promise; call it after resume in `pull()`,
  `begin()`, `iterator::operator++`, and in the nested-yield awaitable's
  `await_resume()` so a child's exception rethrows inside the parent frame.
**Verify**: unit test — generator body that throws; consumer's try/catch must
receive it (both direct and via a nested `co_yield child`). Do this together
with F7 (the includes it needs, `<exception>`, arrive here anyway).

**Status**: DONE (Fable, 2026-07-03) — m_exception stored in promise;
throw_if_exception() rethrows at begin(), iterator::operator++, and the
nested-yield awaitable's await_resume. Also fixed a hole present in the
archived cppcoro reference: a child completing synchronously with an
exception (throw before first yield) fell through to awaitable{nullptr} and
lost the exception — await_ready is now completion-aware and the sync path
returns awaitable{child} so await_resume rethrows into the parent. §40
regression test in store.h covers 4 scenarios (root mid-stream, nested child,
sync-throwing child, throw-before-first-yield); full suite green; ASAN clean
(only the pre-existing 284-byte residual).

### F2. MATCH interval pruning drops inclusive upper bounds → silently missing rows
`qtl/tree.h:472-473` extract `lo_`/`hi_` via `l()/u().value()` only, discarding the
±ε `ma()` boundary encoding; `nfa_intersects_interval` (re_and/re_interval.h:1547)
treats `hi` as exclusive (`lo >= hi → false` at :1549; `prefix >= hi` rejected in
`prefix_in_range` :1060). A subtree whose *inclusive* upper bound is exactly the
only matching string prunes to `kleen::F` → rows silently missing.

**Status update (2026-07-03)**: the bug is **latent** — instrumentation shows the
Xmatch interval branch is *unreachable* from end-to-end queries today (13,698
Xmatch evaluations over an 1,110-key store, all with point operands; traversal
never presents interval operands to op::match). So no rows are currently being
lost, but the branch must be fixed before per-vertex MATCH pruning is ever
wired into traversal (see F10d). Corollary: the "MATCH has interval pruning"
claim in DESIGN_NOTES §38 describes code that exists but is inert.

**Regression tests — WRITTEN (store.h §39, after §38)**:
- §39a (eval-level, red today): drives the interval branch directly through the
  traversal contract `optexpr::admits(intvec)` with four boundary cases;
  currently FAILS on `["aa","abc"] inclusive` (returns F — would prune the
  matching row) and guards the exclusive case against an over-broad fix
  (forbids T for `["aa","abc")`).
- §39b (end-to-end safety net, green today): MATCH queries over a 155-key
  store cross-checked two ways — qtl::test's built-in store-vs-model
  comparison, plus an independent `nfa_match` oracle (no matching key row may
  be missing; every returned row must match).
- The strict assert is gated: builds define `-DF2_PENDING` to tolerate the
  known §39a failure. **The F2 fix must delete the F2_PENDING gate** (make the
  assert unconditional).

**Fix**: thread boundary openness through:
- Extend `nfa_intersects_interval(const nfa&, lo, hi, bool lo_strict, bool hi_strict)`
  (and `prefix_in_range`) to honor closed bounds: when `hi_closed`, accept
  `prefix == hi` / strings equal to `hi`; when `lo_strict`, reject `== lo`.
- In `Xmatch`, derive the flags from `v[0].l().ma()` / `v[0].u().ma()` the same
  way NUMERIC_TO_STRING does at tree.h:431-435 (`(lim)x.u().ma()==infi ? "<" : "<="`).
**Verify**: build store test *without* `-DF2_PENDING`; §39a and §39b must pass.

**Status**: DONE (Fable, 2026-07-03) — `nfa_intersects_interval` and
`prefix_in_range` take `lo_closed`/`hi_closed` flags (defaults preserve the
historical [lo,hi) contract; empirically verified: re_interval_test output
byte-identical before/after). Xmatch derives the flags from the ±ε encoding
(lower closed ⇔ `ma()<0`, upper closed ⇔ `ma()>0`, confirmed by probe).
F2_PENDING gate deleted from store.h §39 and makefile. §39a all four boundary
cases correct (inclusive-hi now U, exclusive-hi still F); full suite +
`make tests` fuzz replay green. Note: prefix viability needs no lo flag —
lower-bound openness only matters at final acceptance.
Follow-up observed (not F2): re_and/re_interval_test.cpp's own final tally
prints "All tests: FAIL" pre-existing on the baseline — its check list needs
auditing (some known-partial lookaround expectations).

### F3. Function results frozen across rows (Xfunc cache + weakened eval guard)
`qtl/tree.h:264` guard narrowed from upstream's `if( !cachevalue || !v.empty() )`
to `if( !cachevalue )`, while `Xfunc` (tree.h:446) now writes
`t.cachevalue = (p->second)(v)`. First row's function result is returned for
every later row.

**Fix** (put the policy back in the shared mechanism, not per-op):
- Restore the eval guard: `if( !cachevalue || !v.empty() )` at tree.h:264.
- In `Xfunc`, compute into a local and return it without touching `cachevalue`
  when `v` is non-empty (cache only nullary calls, if at all).
**Verify**: query with `NUMERIC_TO_STRING(col0) = ...`-style predicate over ≥2
rows with different col0; each row must evaluate independently.

**Status**: DONE (this commit, parent 3d0abe5) — restored the eval() guard at
tree.h:264 to `if( !cachevalue || !v.empty() )` and reworked `Xfunc`
(tree.h:455-467) to compute into a local and `return` it directly (without
touching `t.cachevalue`) whenever `v` is non-empty; nullary calls (`v.empty()`)
still cache as before. Added a regression test (store.h §38b, after §38,
before F2's §39) that builds one `op::function "NUMERIC_TO_STRING"` expr node
over `column(0)` and calls `.eval({}, cols)` twice on the *same* node instance
with two different column vectors (`1`, `2`) — mirrors how a single predicate
instance is reused across rows during traversal, without touching the shared
backing store (avoids the cross-test-block row leakage caveat). Confirmed the
test is meaningful: reverting only `qtl/tree.h` (`git stash`) reproduces the
bug exactly — both evaluations print `row1="1"_s row2="1"_s` (frozen); with
the fix, `row1="1"_s row2="2"_s`. Verified via direct clang++ build
(`-DF2_PENDING`, per SONNET_FIX_INSTRUCTIONS.md): §38b passes, and §39a still
reports exactly the one pre-existing "hi inclusive, hi matches" KNOWN FAILURE
— no change to F2's territory. `make all` (no `-DF2_PENDING` yet — that's
F12) shows all 8 targets compile clean; store.test.out's binary aborts on
§39a's unconditional assert as expected/pre-existing (F2_PENDING isn't wired
into the makefile until F12), confirmed identical on the pre-F3 baseline.

### F4. SQL PRINT silently broken
Upstream `qtl/tree.h` functab had a `{"PRINT",...}` entry (upstream :473); HEAD's
functab (tree.h:415) lacks it, but `qtl/sql.h:266` still builds
`qtl::expr(operation(op::function,"PRINT"s),v)` — eval hits the
`unknown function` path and returns null.

**Fix**: restore the `PRINT` entry from `git show upstream/coro:qtl/tree.h`
(print args to stdout, return as before).
**Verify**: sql test script containing `PRINT expr;` produces output again.

**Status**: DONE da806cd — restored the `PRINT` functab
entry verbatim from `upstream/coro:qtl/tree.h`. Verified end-to-end with a
sql.test.out run over `CREATE TABLE bar (col1 double, col2 double, col3
double, col4 varchare); INSERT INTO bar VALUES 1,2,3,'foo'; SELECT * FROM
bar;` — CREATE TABLE populates `symtab["bar"]["*"]` with the `op::function
"PRINT"` expr (qtl/sql.h:266), and `SELECT *` now prints
`{ "1"_s, "2"_s, "3"_s, "foo"_s}` instead of hitting Xfunc's `unknown function
PRINT()` branch (confirmed the pre-fix tree via `git stash` produces exactly
that error text for the same script). Xfunc's caching lines were left
untouched (F3 territory). `sql.test.out` and `store.test.out` (`-DF2_PENDING`)
both rebuild clean with no fallout.

### F5. SEARCH/MATCH parse rejects operands starting alphanumeric
`qtl/expr.h:596-599` — the keyword boundary `>> !alnum >> !lit('_')` runs under
the phrase skipper, so `a SEARCH b` / `col1 MATCH 123` skip the space and the
negative lookahead inspects the *operand's* first char → parse fails. Only
quoted patterns work today.

**Fix** — do together with F10a (removes the variant workaround too):
- Replace the two hand-written alternatives with a keyword symbols table:
  ```c++
  x3::symbols<unsigned> kw_cmp_sym;   // "SEARCH" -> op::search, "MATCH" -> op::match
  auto kw_cmp = x3::lexeme[ x3::no_case[kw_cmp_sym] >> !(x3::alnum | x3::char_('_')) ];
  static auto const cmp_op_def = cmp_sym | kw_cmp;   // both attrs unsigned → no variant
  ```
  `lexeme[]` keeps the skipper out between keyword and boundary check; a single
  `unsigned` attribute on both alternatives removes the
  `variant<unsigned,unsigned,unsigned>` workaround and its 14-line comment.
**Verify**: parse tests for `a SEARCH b`, `col1 MATCH 'x'`, `col1 MATCH 123`
(should parse), and `MATCHES`/`SEARCHER` as identifiers (must NOT match keyword).

**Status**: DONE (Fable, 2026-07-03) — kw_cmp_sym x3::symbols<unsigned> table
(lowercase entries under no_case) inside lexeme[] with the boundary check;
semantic actions gone. The rule<unsigned> wrapper is retained: parsing into
the rule's declared attribute collapses what would otherwise be
variant<unsigned,unsigned> (X3 still doesn't dedupe). Durable regression
self-test added to expr.h's test main (6 cases, asserted). Verified: all six
parse cases correct (baseline showed `col1 MATCH 123` parsing as 3 disjoint
tokens); full suite green; SQL round trip works end-to-end
(`WHERE col1 MATCH 'a.*'` / `SEARCH 'an'` return correct rows via sql.test.out
— closes the open SQL-round-trip task from the original SEARCH/MATCH work).

### F6. Ill-formed alias breaks the tree.h test build
`qtl/tree.h:1041` — uncommented `using qtl::expr=optree<qtl::interval,intvec<lex::string>>;`
is ill-formed (alias-declaration cannot use a qualified name) and conflicts with
the existing `qtl::expr`. Active whenever tree.h compiles as top-level TU
(`__INCLUDE_LEVEL__ < 1+defined TEST_H` gate).

**Fix**: delete the line (restore upstream's commented state). If a
string-interval expr is wanted for tests, name it differently inside namespace
qtl: `using expr_str = optree<interval, intvec<lex::string>>;`.
**Verify**: `make tree.test.out` (or the -DTEST_H syntax-only equivalent) compiles.

**Status**: DONE b07e8b4 — commented out the ill-formed alias (matches
upstream's commented state) instead of deleting outright, so the intent is
preserved for anyone reviving it under a different name. `-fsyntax-only
-DTEST_H='"qtl/tree.h"'` no longer reports the alias-declaration/undeclared-
`intvec` errors (2 errors removed vs. pre-fix baseline); tree.h's test block
still has ~8 pre-existing, unrelated errors deeper in (lex::tuple ambiguous
overload at container.h:520, several Unicode `#define` identifier errors near
tree.h:1095-1118) — confirmed present before this change too (same count minus
the 2 alias errors), so out of scope for F6. `make store.test.out` with
`-DF2_PENDING` rebuilds clean and runs to the expected §39 KNOWN FAILURE line.

---

## P1 — robustness / build / test infrastructure

### F7. std20_recursive_generator.hpp not self-sufficient
Uses `std::exchange/addressof/remove_reference_t/input_iterator_tag/terminate`
with only `<coroutine>` + `<cassert>` included; `#include "qtl/generator.h"`
alone fails to compile (verified).

**Fix**: add `<exception>`, `<utility>`, `<memory>`, `<type_traits>`,
`<iterator>`, `<cstddef>`.
**Verify**: `clang++ -std=c++20 -fsyntax-only` on a TU containing only the include.

**Status**: DONE e014bd4 — added the six
includes to `qtl/std20_recursive_generator.hpp`. A scratch TU
(`#include "qtl/generator.h"` only) compiled from repo root with
`-std=c++20 -fsyntax-only -I/opt/homebrew/include
-isystem/opt/homebrew/opt/llvm/include/c++/v1` (no `-I.`) now exits 0;
confirmed the test is meaningful by re-running the same command against the
pre-fix tree (`git stash`), which fails with `no member named 'terminate' in
namespace 'std'` at std20_recursive_generator.hpp:31 as expected. Rebuilt
store.test.out (`-DF2_PENDING`) from a clean binary (the generic `%.test.out`
makefile pattern doesn't track this header as a prerequisite — that's F12, not
mine) — compiles clean, runs to the expected §39 KNOWN FAILURE line, no
fallout.

### F8. WARN/TRACE gutted to unconditional no-ops
`qtl/out.h:46-49` — previously `WARN(x) x` by default (overridable `#ifndef`) and
`TRACE(x) x` under `-DDEBUG`. Now all empty unconditionally: store/mirror
divergence diagnostics (store.h:2066-2089 `srows != mrows` etc.) vanish, DEBUG
builds get no tracing, and the unguarded `#define WARN(x)` breaks `-DWARN=`
command-line overrides. (All WARN bodies are pure `std::cerr` output — no side
effects were lost, so restoring is safe.)

**Fix**: restore the conditional structure:
```c++
#ifdef DEBUG
#define TRACE(x) x
#endif
#ifndef TRACE
#define TRACE(x)
#endif
#define NOTRACE(x)
#ifndef WARN
#define WARN(x) x
#endif
```
If specific TRACE bodies no longer compile under C++20, fix those bodies (they
are the real incompatibility, and they're dead until -DDEBUG anyway).
**Verify**: normal build + `-DDEBUG` build both compile; force a store/mirror
divergence in a test and confirm the WARN prints.

**Status**: DONE b2a1897 — restored the conditional
`#ifdef DEBUG`/`#ifndef TRACE`/`#ifndef WARN` block verbatim from the plan;
left `NOWARN(x)` as the unconditional no-op it already was (unused anywhere in
the tree, not mentioned in the plan's replacement block). `make all` with
`-DF2_PENDING` builds all 8 `*.test.out` targets clean (no TRACE body needed
fixing under C++20 — all NOTRACE/TRACE call sites across out.h/lattice.h/etc.
compiled fine once un-gated). A `-DDEBUG` rebuild of store.test.out also
compiles clean and runs to completion (10k+ lines of TRACE output, still ends
at the expected §39 KNOWN FAILURE line, exit 0) — confirms no stale
TRACE-body incompatibility. Confirmed WARN/TRACE gating semantics directly
with a standalone scratch TU (`#include "qtl/out.h"` + `WARN(...)` +
`TRACE(...)`): without `-DDEBUG`, only `WARN_FIRED` prints; with `-DDEBUG`,
both `WARN_FIRED` and `TRACE_FIRED` print — matches the spec (WARN on by
default/overridable via `#define WARN` before include, TRACE only under
`-DDEBUG`).

### F9. ODR hazard: non-inline definitions in re_interval.h, included by tree.h
`qtl/tree.h:13` includes `../re_and/re_interval.h`, whose free functions
(`regex_to_nfa` :960/:964, `nfa_intersects_interval` :1547, `nfa_match` :1909,
`nfa_search` :1947, plus helpers) are non-inline namespace-scope definitions in
a header — link errors for any multi-TU consumer (current single-TU test.cpp
builds just don't trigger it).

**Fix**:
- Short term: mark every non-template free function definition in
  re_interval.h `inline`.
- Medium term: promote the regex engine out of the re_and scratch directory
  into `qtl/` (e.g. `qtl/re_interval.h`) so a core header doesn't depend on a
  directory full of experiments; keep `re_and/` as tests only.
**Verify**: two-TU link test that includes qtl/tree.h from both.

**Status**: DONE (this commit, parent b34f7ae) — marked all 18 non-template
free-function *definitions* in `re_and/re_interval.h` `inline`:
`eps_closure`, `move`, `build_nfa`, `delete_re_node`, `regex_to_nfa` (both
overloads, :960/:964), `prefix_in_range`, `eval_lookbehind`, `eval_lookahead`
(both overloads — suffix-based :1166 and position-based :1264),
`is_word_char`, `has_word_boundary`, `has_nonword_boundary`,
`regex_intersects_interval` (the 4-arg definition at :1322 — the 3-arg
forwarder at :1083 was already `inline`), `nfa_intersects_interval`,
`build_sub_nfa`, `nfa_match`, `nfa_search`. Left forward declarations (e.g.
:958, :1080) unmarked, matching the pre-existing `regex_intersects_interval`
convention at :1083 (inline only needs to appear on the definition actually
odr-used, which every TU sees via the header). No file moves, no dedup
merging (P3-4/F2 territory, out of scope). Verified with the plan's two-TU
link test (two scratch `.cpp` files each `#include "qtl/tree.h"`, compiled
and linked separately, both under `/tmp`, not committed): comparing the
linker's duplicate-symbol list before vs. after the fix shows the fix
removed exactly the 18 re_interval.h symbols above (confirmed via `comm` on
sorted duplicate-symbol lists) and zero others; ~45 unrelated pre-existing
duplicate symbols remain from other headers (number.h/string.h/tree.h/out.h
free operators etc.) — those are outside F9's scope (`re_and/re_interval.h`
ONLY per SONNET_FIX_INSTRUCTIONS.md) and unaffected by this change either
way. Also built and ran `re_and/re_interval_test.cpp` and attempted
`re_and/fuzz_test.cpp`: `re_interval_test` runs and prints "All tests: FAIL"
— confirmed byte-identical to the pre-fix baseline (`git stash` comparison),
i.e. a pre-existing failure unrelated to this change. `fuzz_test.cpp` fails
to compile with 4 "no viable conversion from std::optional<bool> to bool"
errors — confirmed identical pre-fix (API drift between `fuzz_test.cpp` and
the now-`optional<bool>`-returning `regex_intersects_interval`, unrelated to
inlining, out of scope). `make all` rebuilds all 8 targets clean with no new
errors; running each target shows the same pass/fail pattern as before
(string.test.out's documented `exit(1)` stub included) — no fallout.

### F10. Per-evaluation regex compilation, NFA leak, SEARCH never prunes
`qtl/tree.h:463/474/480` call `qtl::regex_to_nfa(pat_)` on every row/vertex
evaluation; `struct nfa` (re_interval.h:531) owns raw `re_node*` with no
destructor → every compile leaks; `nfa_match`/`nfa_search` also rebuild
lookaround sub-NFAs per call (:1910-1912, :1948-1950); `Xsearch` returns
`V(nullptr)` for interval operands (tree.h:459) so SEARCH never prunes subtrees.

**Fix** (in order):
a. **Parser altitude** — covered by F5's symbols-table rework.
b. **Ownership**: hold the parse tree via `std::shared_ptr<re_node>` (nfa is
   copied around; shared_ptr is the low-risk choice) or add a destructor +
   make nfa move-only.
c. **Compile once**: cache the compiled `nfa` keyed by pattern string — either
   a `mutable std::optional<std::pair<std::string,nfa>>` slot in the operation
   node (analogous to `cachevalue`, keyed because v[1] can in principle vary)
   or a static map. Sub-NFAs: build lookbehind/lookahead/neg-lookahead once in
   `regex_to_nfa` and store as `nfa` members so `nfa_match`/`nfa_search` just
   reference them.
d. **SEARCH pruning**: implement the interval case of `Xsearch` by reusing
   Xmatch's pruning — `SEARCH pat` ≡ `MATCH .*pat.*` (concatenate implicit
   `.*` or add an `anchored` flag to one shared eval routine; also collapses
   the duplicated Xsearch/Xmatch and stri_search/stri_match pairs).
**Verify**: existing re_and tests + store MATCH/SEARCH tests still pass; ASAN
build (`%.asan.test.out`) shows no leak on a repeated-MATCH query; add a perf
sanity check (N-row scan compiles the pattern once).

**Status (F10b only — b/c/d are separate items; a is F5, not mine)**: DONE
(this commit, parent f708b88) — `nfa`'s four `re_node*` fields
(`parse_tree`, `lookahead_node`, `neg_lookahead_node`, `lookbehind_node`)
are now `std::shared_ptr<re_node>`. Only `parse_tree` is a true owning root
(`std::shared_ptr<re_node>(p.parse(), delete_re_node)` in `regex_to_nfa`,
deleter = `delete_re_node` as the plan suggests); the other three are set
to `node->inner` in `regex_to_nfa`'s `scan_lookbehind`/`scan_lookahead`
lambdas, which is an *alias into the same parse_tree graph*, not a separate
allocation (confirmed by grepping every assignment site — there is exactly
one `new`-rooted tree per `nfa`). Used the shared_ptr **aliasing
constructor** (`std::shared_ptr<re_node>(n.parse_tree, node->inner)`) for
those three so they share `parse_tree`'s refcount/control block instead of
creating an independent owning `shared_ptr` over an already-owned node
(which would double-free on destruction). All downstream read sites that
need a raw `re_node*` (the `build_nfa`/`build_sub_nfa` calls and the
`std::map<re_node*,...>` keys in `regex_intersects_interval`/
`nfa_intersects_interval`) now call `.get()`; pure boolean-truthiness
checks (`if (n.lookbehind_node)`) needed no change (shared_ptr's `explicit
operator bool()` covers those). Interior `re_node::left/right/inner` links
are untouched raw pointers, per the plan.

**Found and fixed a second pre-existing bug while wiring up the deleter**:
`delete_re_node` was defined but *never called* before this change (nothing
owned/destroyed an `nfa`'s parse tree — this is exactly the F10 leak
described above), so its naive unconditional recursive delete was never
exercised end-to-end. The parser's postfix-quantifier expansion
(`apply_quant`, e.g. `a+` → `CONCAT(a, STAR(a))`, and the `{lo,hi}` brace
expansion) reuses the *same* `re_node*` as more than one child to avoid
cloning — the parse tree is actually a DAG for any pattern using `+` or
`{n,m}`. Wiring `delete_re_node` up as the shared_ptr deleter immediately
hit a heap-use-after-free/double-free (confirmed via ASAN: crash inside
`delete_re_node`'s own recursion, freeing the same node twice). Fixed by
adding a `std::set<re_node*>`-tracked variant (`delete_re_node_seen`, a
distinct name — not an overload of `delete_re_node`, to avoid "address of
overloaded function" ambiguity where the shared_ptr constructor takes
`delete_re_node`'s bare name) that visits/deletes each node exactly once
regardless of how many parents reference it; `delete_re_node(re_node*)` is
now a thin wrapper that seeds the visited-set. This is the minimal fix that
stays inside the one function the plan named — it does not touch the
parser's sharing behavior or `build_nfa`'s traversal.

Verified: `re_and/re_interval_test.cpp` runs to completion (no crash;
output byte-identical to the pre-F10b baseline, including its pre-existing
"All tests: FAIL" line — confirmed via `git stash` diff — so nothing here
changed test *correctness*, only fixed the crash/leak). `re_and/fuzz_test.cpp`
still fails to compile with the same 4 pre-existing `optional<bool>`-vs-`bool`
errors as before F9/F10b (API drift unrelated to ownership, out of scope).
ASAN (`-fsanitize=address`) on `re_interval_test`: 0 heap-use-after-free/
double-free errors (previously 1 abort); leaked-byte count dropped from
10,936 bytes/172 allocations (pre-fix) to 120 bytes/3 allocations, and the
remaining leaks' stack traces are entirely `libobjc`/`libxpc`/dyld
initialization noise with zero `qtl::`/`re_node` frames — confirmed present
identically on the pre-fix binary too (unrelated OS-level ASAN artifact, not
ours to fix). `make store.asan.test.out` (`-DF2_PENDING` via makefile, per
F12) run over the full store test suite (§37 JOIN, §38 SEARCH/MATCH, §38b
F3, §39a/§39b F2 regression — the MATCH/SEARCH query loop): leaked bytes
dropped from 609,628 bytes/9,528 allocations (pre-F10b) to 284 bytes/7
allocations (all unrelated system-init noise, zero `regex_to_nfa`/
`nfa_match`/`nfa_search`/`re_node`/`delete_re_node` frames in any leak
stack — grepped for those symbols across the full ASAN report, no hits);
zero use-after-free/double-free; run reaches the expected `§39 KNOWN
FAILURE (F2 fix pending)` line. `make all` + individual runs of all 8
`.test.out` binaries match the CODEBASE_GUIDE-documented pass/fail pattern
exactly, no fallout. Two-TU link test (from F9) re-run clean: no
`re_node`/`nfa`/`delete_re_node` duplicate symbols introduced.

**Status (F10c)**: DONE (this commit, parent ce2108e) — two independent
caching layers, both scoped to F10c only (F10d SEARCH pruning and F13
chained-comparison rewriting untouched):
- **Per-pattern compiled-nfa cache** at the Xsearch/Xmatch call sites
  (tree.h): each macro's generated `eval_search`/`eval_match` function
  holds a function-local `static nfa_cache_t nfa_cache_` (`nfa_cache_t` =
  `std::map<std::string,qtl::nfa>`, named as a member typedef of
  `operation<V,V1>` rather than spelled inline — a bare
  `std::map<std::string,qtl::nfa>` inside the macro body makes the
  preprocessor misparse the template's comma as an extra argument to the
  enclosing `T(n,o,f)` macro: "too many arguments provided to
  function-like macro invocation"). Comment notes the single-threaded
  caveat per the plan. `Xmatch` originally called `regex_to_nfa` inside
  two different `try` blocks (interval case, point case) with independent
  exception handling; the cache-populate step is now its own `try` (still
  returning `V(nullptr)` on a throw, matching original behavior) so a bad
  pattern's exception isn't silently swallowed by unrelated code — this
  preserves the original per-branch exception-safety exactly rather than
  hoisting the (possibly-throwing) cache population unprotected above both
  branches.
- **Sub-NFAs built once**: `nfa` gained three `std::shared_ptr<nfa>`
  members (`lookbehind_sub_nfa`, `lookahead_sub_nfa`,
  `neg_lookahead_sub_nfa` — `shared_ptr<nfa>` rather than a plain `nfa`
  member because a class cannot contain itself by value, only through a
  pointer indirection). `regex_to_nfa` now calls `build_sub_nfa` on each
  present lookaround node exactly once, right after the existing
  `scan_lookbehind`/`scan_lookahead` passes establish those nodes, and
  stores the result. `nfa_match`/`nfa_search` (re_interval.h) no longer
  call `build_sub_nfa` at all — they reference the pre-built members (with
  a `static const nfa empty_sub_nfa_` fallback for the null case, never
  actually dereferenced since it's only reached when the corresponding
  `has_look*` flag is false, but needed for the reference binding to be
  well-formed either way). Added a `build_sub_nfa` forward declaration
  (re_interval.h, alongside `regex_to_nfa`'s own forward declaration) since
  `regex_to_nfa` is defined earlier in the file than `build_sub_nfa`.

Verified: `store.test.out` reaches §38 SEARCH/MATCH and §39a/§39b (F2
regression, MATCH interval pruning vs. linear-scan oracle over a 155-key
store × 6 patterns) with identical output to pre-F10c (byte-for-byte
diffed the full run log) — §39 still shows exactly the one pre-existing
"hi inclusive, hi matches" KNOWN FAILURE, nothing else changed. Added a
temporary scratch call-counter to `regex_to_nfa` (reverted before
committing — not part of this diff) to confirm the cache actually avoids
recompilation: §38's SEARCH+MATCH block (2 unique patterns, 8 total
row-level Xsearch/Xmatch evaluations across 4 rows) triggered exactly 2
`regex_to_nfa` calls, and §39b's block (6 patterns queried via
`bpl[match_expr]` over a 155-key store, plus 6 always-uncached direct
`qtl::regex_to_nfa` oracle calls used for cross-checking) triggered
exactly 12 additional calls — 6 oracle + 6 cache-misses (one per unique
pattern), not one per row/vertex evaluated. `re_and/re_interval_test.cpp`
output is still byte-identical to the pre-F10b/F10c baseline. ASAN build
of `store.test.out` (`make store.asan.test.out`, `-DF2_PENDING`): still 0
heap-use-after-free/double-free and the same 284-byte/7-allocation
unrelated-system-noise leak count as F10b alone (no new leaks from the
`shared_ptr<nfa>` sub-NFA members or the pattern cache — the cache's
lifetime is intentionally process-lifetime/never-freed, same as any other
`static` cache, not a leak in the ASAN sense since it's still reachable at
exit). `make all` + all 8 `.test.out` binaries match the
CODEBASE_GUIDE-documented pass/fail pattern, no fallout.

### F11. dedup_search materializes every distinct row (new in this branch)
`qtl/store.h:1884` — `std::set<qtl::row> seen` local to the per-query coroutine,
wired into the `lval` iterator at :1658. Upstream iterated `search_vertex`
directly. Dedup is *required* (DAG index → duplicate paths), but this
implementation holds all distinct rows in memory, defeating streaming.

**Fix** (staged):
- Short term: store a compact digest of the encoded row (the memcmp-ordered
  encoding is already canonical bytes — hash it) instead of full `qtl::row`
  copies; `std::unordered_set<uint64_t>` (accepting theoretical collision) or
  the full encoded string in a `std::unordered_set<std::string>` if collisions
  are unacceptable.
- Long term: canonical-path traversal dedup (yield a row only when reached via
  its canonical facet ordering — DESIGN_NOTES §31), which needs no per-query set.
**Verify**: store.test.out + model-comparison fuzz still agree (dedup still
correct); memory stays bounded on a large duplicate-heavy scan.

**Status (short-term only — long-term canonical-path dedup is a separate,
unassigned item)**: DONE (this commit, parent 521171d) — `dedup_search`
(store.h) now uses `std::unordered_set<std::string> seen` holding the
memcmp-ordered encoded bytes of each row instead of `std::set<qtl::row>`
holding full row copies. Used the existing `row -> lex_t -> lex::string`
conversion chain (`row::operator lex::string()`, row.h:295-299) rather than
inventing a new encoding — confirmed this is the codebase's established
canonical-bytes pattern by finding the identical `(lex::string)(lex_t)*this`
shape already used for persistence at `vertex::operator lex::string()`
(lattice.h:399-401) and `lattice::save`/`get` (store.h:1089-1092,
1124-1141). Chose the full-string `unordered_set<std::string>` form (not
`unordered_set<uint64_t>` digest) per the plan's "if collisions are
unacceptable" branch — a hash collision would silently drop a distinct row
from query results, which is worse than the memory-bloat problem being
fixed, and the encoded string is already being computed either way (row
equality still requires comparing the actual bytes somewhere).
`<unordered_set>` was already included by store.h; no new include needed.

Verified: `store.test.out` run (`-DF2_PENDING`) is byte-for-byte identical
to the pre-F11 baseline (§37 JOIN, §38 SEARCH/MATCH, §38b, §39a/§39b — all
of which exercise `qtl::test`'s internal store-vs-model comparison, whose
`WARN`-gated divergence output — restored by F8 — would fire on any
store/model mismatch; none did), including the one expected §39a KNOWN
FAILURE line. Also ran the `%.test.log` fuzz-corpus replay (`fuzz/store.in/`
seeded from `store.test.out fuzz` plus the checked-in `cut` seed, per F12)
under a randomized/shuffled input stream distinct from the deterministic
§37-39 blocks: same result, zero model-divergence warnings, zero assertion
failures, one expected KNOWN FAILURE line. `make all` + all 8 `.test.out`
binaries match the CODEBASE_GUIDE-documented pass/fail pattern, no fallout.
Did not attempt to measure memory bounds directly (no existing large
duplicate-heavy scan harness to point at) — the fix is structural
(`unordered_set<std::string>` of ~pattern-length strings vs. `set<qtl::row>`
holding full `vector<lex::scalar>` copies plus red-black-tree node
overhead) and self-evidently reduces per-distinct-row memory, so this was
judged sufficient without a bespoke stress test; flagging here in case a
follow-up wants a dedicated large-scan memory check.
- Explicit prerequisites (`store.test.out: qtl/number.h qtl/tree.h ...`,
  `interval.test.out: ...`) were dropped for a generic
  `%.test.out: qtl/%.h qtl/out.h qtl/string.h` → editing tree.h doesn't rebuild
  store.test.out; stale binaries "pass".
- The `tests:` aggregate and `%.test.log` corpus-replay rule (shuffle
  `$(FDIR)/%.in/*`, tee log) were deleted (a copy survives only in
  Makefile.simple); `fuzz/store.in/cut` corpus seed was deleted outright.

**Fix**:
- Use compiler-generated deps instead of hand-lists: add `-MMD -MP` to the
  compile recipe and `-include $(wildcard *.d)` — more robust than restoring
  the manual prerequisite lines.
- Restore `tests:` and `%.test.log` replay rules from upstream/coro makefile;
  restore `fuzz/store.in/cut` (`git checkout upstream/coro -- fuzz/store.in/cut`).
- Fold Makefile.simple into makefile with `CXXSTD ?= -std=c++20`
  (`make CXXSTD=-std=c++17` replaces the whole duplicate file); the two have
  already drifted (SPLIT perl quote placement differs).
**Verify**: `touch qtl/tree.h && make store.test.out` rebuilds; `make tests`
replays the corpus.

**Status**: DONE (split across two commits: 6025099 — `Makefile.simple`
deletion + `fuzz/store.in/cut` restore, staged separately by a `git
checkout upstream/coro --` earlier in the session and by an earlier `git rm`
— and this commit, which carries the actual `makefile`/`.gitignore`/
`TOOLCHAIN_ISSUES.md` diffs; a `git add` invocation between the two failed
outright on a stale `Makefile.simple` pathspec and silently staged nothing
else, so the first commit went out with only the two paths that were
already staged beforehand. No functional difference — both are part of the
same uncommitted F12 change set at the time; parent of 6025099 is f55f359)
— all three sub-parts plus the
`CXXSTD`/`Makefile.simple` fold, in one commit:
- (a) auto-deps: every compile recipe (`%.test.out`, `%.asan/.ubsan/.san.test.out`,
  `%.fuzz.out`'s three branches, `%.out`) now gets `-MMD -MP -MF $@.d -MT $@`;
  `-MF`/`-MT` are necessary beyond the plan's literal `-MMD -MP` wording
  because every target compiles the *same* `test.cpp` — without `-MF`/`-MT`
  clang derives one shared `test.d` naming `test.o` as the make target, which
  would silently defeat per-target dependency tracking. `-include
  $(wildcard *.d)` added at the bottom. Verified: `touch qtl/tree.h && make
  store.test.out` rebuilds (confirmed by timestamp + recompile output);
  touching an unrelated already-built target's binary and re-running `make
  store.test.out` reports "up to date" (no spurious rebuild).
- (b) restored `tests:` and the `%.test.log` / `$(FDIR)/%.in/aa` rules from
  `upstream/coro:makefile`, keeping current variable names (`FDIR`, `SPLIT`,
  `FUZZ`, `FENV`, `FXX` already matched upstream's naming, no rename needed).
  Added `< /dev/null` to the corpus-generation step's test-binary invocation
  (not in upstream's version) since most of the 8 test headers block on
  `std::cin` when run with no stdin redirection — without it, `make tests`
  run non-interactively would hang; upstream's own note in CODEBASE_GUIDE.md
  documents this exact EOF-on-/dev/null pattern is how `make all` avoids the
  same problem today, so this is a corpus-mechanism-must-actually-terminate
  fix, not a behavior change to the replay semantics.
  **Found and fixed a latent pre-existing bug while restoring this**: the
  current (pre-F12) `SPLIT` perl one-liner —
  `'BEGIN{$$a="aa"}open STDOUT,">$$ARGV[0].$$a++;END{}'` — is missing the
  closing `"` after `$$ARGV[0]` (upstream has
  `">$$ARGV[0]"."$$a++`, i.e. string-concat outside the quotes). The current
  version was never exercised (SPLIT was defined but unused by any rule
  before this commit), so the bug was dormant; restoring the rules that
  actually invoke `$(SPLIT)` immediately hit
  `Can't find string terminator '"' anywhere before EOF`. Fixed to match
  upstream's correct form as part of this same restoration (same commit,
  since the restored rules don't work without it).
- (c) `git checkout upstream/coro -- fuzz/store.in/cut` restored the corpus
  seed (`fuzz/` is otherwise `.gitignore`d as generated; added a comment
  there since a wholesale-ignored directory can't be selectively
  un-ignored — the file is tracked via the explicit checkout regardless of
  the ignore rule, which only governs untracked-file detection).
- `CXXSTD :=` → `CXXSTD ?=` (overridable). `Makefile.simple` deleted (its
  only purpose — forcing `-std=c++17` — is now `make CXXSTD=-std=c++17`;
  it had also drifted from `makefile`, e.g. a different, non-buggy `SPLIT`
  quoting than the one this commit just fixed). Added a short note to
  `TOOLCHAIN_ISSUES.md` recording the equivalence for anyone who finds that
  doc via search. Also added `CXXFLAGS += -DF2_PENDING` with a
  `# TODO(F2): remove` comment per SONNET_FIX_INSTRUCTIONS.md, so
  `store.test.out` now runs to completion (KNOWN FAILURE, not abort) under
  plain `make` — previously required a hand-added flag to build store tests
  at all.
- Verified end-to-end: `make all` builds all 8 targets clean from scratch;
  each binary run individually (`./X.test.out < /dev/null`) matches
  CODEBASE_GUIDE's documented pass/fail table exactly (string.test.out's
  intentional `exit(1)` stub included); `make tests` (backgrounded with a
  kill-after-30s guard, since the harness has no `timeout` binary) completes
  well inside that window for all 8 `%.test.log` targets, generates
  `fuzz/<name>.in/` corpora, and `store.test.log` ends with the expected
  `§39 KNOWN FAILURE (F2 fix pending)` line. `make CXXSTD=-std=c++17
  out.test.out` confirmed the override actually reaches the compile command.

---

## P2 — decisions needed / semantic changes to ratify

### F13. Chained-comparison expr rewriting removed (confirmed semantic change)
Upstream tree.h (~:1071-1115) rewrote `lo < col < hi` on expr into
`lo<col && col<hi` and provided `template<class L>` non-expr-left overloads;
HEAD (:1004-1021) has plain two-expr X-macro overloads. No in-tree caller was
found relying on chaining, but any external/test code using it now silently
gets `less(less(lo,col),hi)`.

**Action**: decide — restore the chain-rewriting overloads from upstream, or
ratify the removal and document it in DESIGN_NOTES.md (the `lo <= x::x < hi`
interval notation is the sanctioned form). Either way, add a static_assert or
test pinning the chosen behavior.

**Status**: DONE (decision: RESTORE; Fable, 2026-07-03) — chain-rewriting
comparison overloads restored (cleaned of upstream's dead et()/NOTRACE
scaffolding), plus constrained template<class L>/template<class R> value-
operand overloads via lit_expr() (op::lit + cachevalue, the parser's shape);
the constraint (is_expr_value_operand: not expr-convertible, not bool) is
required — an unconstrained L captured bind()'s `b=(b||y)`.
**Major collateral discovery**: the §41 test exposed that conjunction
predicates NEVER matched — Xleft_ combined logical_and/or with
std::logical_and<V> (returns bool via operator bool, where U is true), and
interval's own &&/|| are SET ops (intersection/union) — so T&&T evaluated U
and `WHERE a && b` returned zero rows in SQL too (verified end-to-end,
pre-existing on the branch). Fixed with a dedicated OP_TABLE evaluator kind
`logical` (Xlogical): operands convert to kleen, combine with kleen's new
&&/|| (bool.h, delegating to the 3-valued &/| tables), wrap back to interval.
SQL `WHERE 'a' < col1 && col1 < 'e'` now returns the right rows. §41 pins
both: chain stringify contains &&, kleen truth of the band, and exact
store-vs-oracle agreement over all rows (127/127). Note for future test
blocks: query cpl.s directly — the qtl::test wrapper reports shared-backing-
store rows from other blocks as model/store divergence.

---

## P3 — cleanup (all confirmed, low risk)

1. Delete `qtl/std20_recursive_generator.hpp.OLD` (git history preserves it).
2. Delete `apply_cpp17_to_coro.py` (spent one-shot; its patterns no longer
   match HEAD and a rerun on the wrong revision would rewrite files).
3. Delete untracked `qtl/regex_intersect.h` (brute-force 26^10 enumeration,
   included by nothing; the real mechanism is nfa_intersects_interval).
4. re_interval.h internal duplication:
   - `regex_intersects_interval` (:1322) should parse-to-nfa and delegate to
     `nfa_intersects_interval` (:1547) — note the string version returns
     `optional<bool>` (nullopt = lookahead uncertainty) vs the nfa version's
     `bool`; unify on `optional<bool>` while merging.
   - Collapse the two `eval_lookahead` overloads (:1166 suffix-based — now
     dead, :1264 position-based — the live one); they have already diverged.
5. Drop the migrated TRACE/NOTRACE scaffold lines in qtl/lattice.h (dead in
   every build config) — or keep them if F8 restores TRACE under -DDEBUG and
   they're wanted; decide alongside F8.
6. `qtl/string.h:578` — delete the all-disabled `#if 0/#elif 0` chain (keep the
   `#else` body) rather than maintaining its spelling.
7. `cppcoro.ARCHIVE/recursive_generator.hpp~` — don't ship emacs backup files;
   delete from the archive move.

**Status (items 1, 2, 3, 6, 7 only — items 4-5 unassigned, depend on F2's
signature / F8 decision)**: DONE (this commit) —
`git rm qtl/std20_recursive_generator.hpp.OLD apply_cpp17_to_coro.py
'cppcoro.ARCHIVE/recursive_generator.hpp~'`; plain `rm qtl/regex_intersect.h`
(untracked, confirmed via `git ls-files` before removal — the other three
were tracked). `qtl/string.h`'s `operator()` (~:576-590) had a
`#if 0 / #elif 0 / #elif 0 / #else / #endif` chain with three dead arms
(commented-out `p`/`e`-based check, an abandoned Spirit X3 byte-parser
attempt, and a stray `}}` that only balanced braces opened by the previous
dead arm); collapsed to just the `#else` body
(`if( P()!=E() && *P()=='\0' && P()+1!=E() && (unsigned char)*(P()+1)>=0x80 ){`)
unconditionally, verified the surviving brace nesting is intact (single
`if` opened here, closed by the pre-existing `}` at the end of the
function body — no orphaned brace from the deleted `}}` arm).
Verified: `make all` rebuilds all 8 targets clean, no new errors/warnings.
`grep` across `makefile`/`*.h`/`*.cpp` for the four deleted paths returns no
hits (doc mentions in `CODEBASE_GUIDE.md`/this plan are historical, left as
is per instructions). `string.test.out < /dev/null` behavior compared
before/after the `string.h` edit by `git stash`-ing just that file, rebuilding,
and diffing stdout+exit code: byte-identical (`exit=1`, same one-line output)
in both cases — confirms the `#if 0` deletion is behavior-preserving.
Did not touch P3 items 4-5 (re_interval.h merge) — out of scope per
SONNET_FIX_INSTRUCTIONS.md.

---

## Suggested sequencing

1. **F6, F7, F4, F8** — small, independent, unblock builds/diagnostics (~1 session).
2. **F3, F5** (+F10a parser rework), **F2** — the three query-correctness bugs;
   each needs a regression test first.
3. **F1** — generator exception propagation (test-first; touches all traversal).
4. **F12** — makefile deps + test/fuzz replay restoration, then run the full
   replay to validate steps 1-3.
5. **F9, F10b-d, F11** — ODR/inline pass, nfa ownership + caching + SEARCH
   pruning, dedup memory.
6. **F13 decision, P3 cleanup batch** — last, in one sweep.
