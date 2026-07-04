# Instructions: executing REVIEW_FIXES_PLAN.md (Sonnet batches)

> **HISTORICAL (2026-07-04)**: all F1–F13 batches herein are COMPLETE, and
> Phase 2 (PHASE2_PLAN.md) is complete through C2b. Stale details below:
> the `-DF2_PENDING` flag no longer exists (F2 landed; §39's assert is
> unconditional); the not-yours lists reference since-completed items. The
> build mechanics (no `-I.`, stdin, exit codes) and working rules remain
> accurate and are referenced by PHASE2_PLAN.md — read this file for those,
> not for task assignments.

You are executing a subset of `REVIEW_FIXES_PLAN.md` (read it first — each item
there has the defect, fix shape, and verify step; this file adds ordering,
build mechanics, and guardrails). Also read `CODEBASE_GUIDE.md` before touching
anything — you need its explanation of the ±ε boundary encoding, kleen
three-valued logic, and the lattice/DAG design to avoid plausible-looking but
wrong edits.

## Scope — what you do and don't touch

**Assigned to you (in this order):**

- Batch 1 (small, independent): **F6, F7, F4, F8**
- Batch 2 (well-specified refactors): **F3, F9 (inline pass only), F12, F10b, F10c, F11 short-term**
- Batch 3 (cleanup): **P3 items 1, 2, 3, 6, 7**

**NOT yours — do not attempt, do not "fix in passing":**
- **F2** (MATCH boundary semantics), **F5/F10a** (Spirit X3 parser rework),
  **F1** (generator exception propagation), **F10d** (SEARCH pruning
  unification), **F11 long-term** (canonical-path dedup), **F13** (decision),
  P3 items 4–5 (re_interval.h internal merge — depends on F2's signature).
  If your change collides with one of these areas, stop and note it instead.

## Build & test mechanics (read carefully)

- Repo root has a stray file named `charconv` that shadows the standard header.
  **Never add `-I.` to a compile.** The makefile pattern is the reference:
  ```
  clang++ -std=c++20 -fno-omit-frame-pointer -I/opt/homebrew/include \
    -isystem/opt/homebrew/opt/llvm/include/c++/v1 \
    -o store.test.out -g3 -DTEST_H='"qtl/store.h"' test.cpp
  ```
  (or just `make store.test.out` etc. — targets: out, string, container,
  number, interval, expr, sql, store `.test.out`).
- **`-DF2_PENDING` is required on store test builds for now**: store.h §39a is
  a deliberate red regression test for F2 (not your item). With `-DF2_PENDING`
  it reports "KNOWN FAILURE (F2 fix pending)" and continues; without it the
  binary asserts. Do not "fix" §39, do not remove the gate, do not mark it
  skipped — just build with `-DF2_PENDING` when verifying your own work.
- `qtl::test` (store.h test section) instances share one backing store within a
  process run — rows inserted by earlier test blocks appear in later blocks'
  queries. If you add a test block, don't assume an empty store (see §39b for
  the tolerant-oracle pattern).
- The store test binary reads stdin; run as `./store.test.out < /dev/null`.

## Working rules

1. **One item = one commit**, message `Fix F<n>: <one line>` (cleanup batch may
   be one commit). End commit messages with the Claude Code co-author trailer.
2. **Run the item's verify step before moving to the next item.** If a verify
   step fails and the fix isn't obvious within one attempt, revert that item,
   record what happened in `REVIEW_FIXES_PLAN.md` under the item (append a
   `**Status**:` line), and move on.
3. Do not commit the session-log clutter in the repo root (`*.compact`, `*.btw`,
   `miss`, `re_and/session-*`, `re_and/test_*` scratch). Stage only files your
   item touches.
4. When an item says "restore from upstream", the reference is
   `git show upstream/coro:<file>` — copy semantics, not necessarily verbatim
   text (the file may have moved/renamed content since).
5. Update the `**Status**:` line under each completed item in
   REVIEW_FIXES_PLAN.md (e.g. `**Status**: DONE <commit hash>`).

## Per-item notes (supplements to the plan — plan text governs)

### F6 — tree.h:1041 ill-formed alias
Delete the line (upstream had it commented). Verify: `make tree.test.out`... note
there is no tree target in `all`; use
`clang++ ... -fsyntax-only -DTEST_H='"qtl/tree.h"' test.cpp` style compile, plus
rebuild one normal target to confirm no fallout.

### F7 — generator header self-sufficiency
Add `<exception> <utility> <memory> <type_traits> <iterator> <cstddef>` to
qtl/std20_recursive_generator.hpp. Verify with a scratch TU containing only
`#include "qtl/generator.h"` compiled `-std=c++20 -fsyntax-only` from repo root
(no `-I.`; put the TU in the repo root so the relative include resolves).

### F4 — restore PRINT
The upstream entry is in `git show upstream/coro:qtl/tree.h` (functab, ~line
473). Add it back to HEAD's functab (tree.h:415 region). The eval path for
unknown functions is Xfunc's `std::cerr << "unknown function ..."` branch —
after the fix PRINT must not hit it. Verify: sql test or a small expr-level
test that evaluates `op::function "PRINT"` and produces output. **Do not**
change Xfunc's caching lines while here — that's F3, a separate commit.

### F8 — restore WARN/TRACE conditionals
Exact replacement block is in the plan. If a `TRACE(...)` body somewhere fails
to compile under `-DDEBUG`, fix that body (usually a stale stream expression),
don't re-gut the macro. Verify: normal build of `all` targets + one
`-DDEBUG` build of store.test.out (with `-DF2_PENDING`).

### F3 — eval guard + Xfunc caching
Two edits: tree.h:264 guard back to `if( !cachevalue || !v.empty() )`; Xfunc
(tree.h:443-453) computes into a local and returns it without writing
`t.cachevalue` when `v` is non-empty. Add a regression test in tree.h's or
store.h's test section: a functab function of a column evaluated over ≥2 rows
with different values must give different results (follow the §38 test-block
style in store.h; remember the shared-store caveat).

### F9 — inline pass (ONLY)
Mark every non-template free-function *definition* in re_and/re_interval.h
`inline` (regex_to_nfa at 960/964, nfa_intersects_interval 1547, nfa_match
1909, nfa_search 1947, regex_intersects_interval 1322, build_nfa/build_sub_nfa,
eval_lookahead ×2, prefix_in_range, delete_re_node, all similar). Do not move
the file, do not merge duplicates (that's P3-4/F2 territory). Verify: two-TU
link test — two .cpp files each `#include "qtl/tree.h"`, compile both, link.

### F12 — makefile restoration
Three sub-parts, one commit:
(a) auto-deps: add `-MMD -MP` to compile recipes and `-include $(wildcard *.d)`;
(b) restore `tests:` aggregate and `%.test.log` corpus-replay rules from
`git show upstream/coro:makefile` (adapt paths, keep current variable names);
(c) `git checkout upstream/coro -- fuzz/store.in/cut`.
Add `CXXSTD ?= -std=c++20` and switch Makefile.simple to a 3-line stub
(`CXXSTD := -std=c++17` + `include makefile`) or delete it and note the
`make CXXSTD=-std=c++17` equivalent in TOOLCHAIN_ISSUES.md.
Verify: `touch qtl/tree.h && make store.test.out` rebuilds; `make tests` runs
(replay logs will include the §39 KNOWN FAILURE line — that's expected; make
sure the replay rule's binaries are built with `-DF2_PENDING` for now, e.g. by
adding it to CXXFLAGS in the same commit and leaving a `# TODO(F2): remove`
comment).

### F10b — nfa ownership
re_interval.h struct nfa (:531) holds raw `re_node*` (parse_tree,
lookahead_node, lookbehind_node, neg_lookahead_node). Switch these to
`std::shared_ptr<re_node>` (nfa objects are copied — shared_ptr is the
low-risk choice; `delete_re_node` at :930 shows the intended teardown for the
node graph — make the shared_ptr deleter call it, and make sure interior
`re_node*` links inside the tree stay raw). Verify: re_and tests
(`re_and/re_interval_test.cpp`, `re_and/fuzz_test.cpp` if buildable) pass, and
an ASAN build of store.test.out (`make store.asan.test.out` + `-DF2_PENDING`)
reports no leaks from a MATCH query loop.

### F10c — compile-once caching
After F10b only. Cache the compiled nfa keyed by pattern string at the Xsearch/
Xmatch call sites (tree.h:457-482): a function-local
`static std::map<std::string, qtl::nfa>` guarded lookup is acceptable
(single-threaded engine; note it in a comment), or a mutable slot in the
operation node if you find a clean one. Also build the three sub-NFAs once in
`regex_to_nfa` and store them as nfa members so nfa_match/nfa_search stop
calling build_sub_nfa per invocation (re_interval.h:1910-1912, 1948-1950).
Verify: §38 + §39b still pass; add a quick timing sanity print (optional).

### F11 short-term — dedup memory
store.h:1884 `std::set<qtl::row> seen` → store the lex-encoded row bytes
(`std::unordered_set<std::string>` of the encoded form — the memcmp-ordered
encoding is canonical, so byte equality == row equality; CODEBASE_GUIDE
explains the encoding). Find the existing row→encoded-bytes conversion rather
than inventing one (grep row.h/path.h for the encode/lex serialization used at
insert time). Verify: store.test.out (§37/§38/§39b exercise dedup paths via
qtl::test), plus the model comparison stays green.

### P3 cleanup (one commit)
1. `git rm qtl/std20_recursive_generator.hpp.OLD`
2. `git rm apply_cpp17_to_coro.py`
3. `rm qtl/regex_intersect.h` (untracked — plain rm)
6. qtl/string.h ~578: delete the `#if 0` / `#elif 0` / `#elif 0` arms, keep the
   `#else` body unconditionally.
7. `git rm 'cppcoro.ARCHIVE/recursive_generator.hpp~'`
Verify: `make all` (with `-DF2_PENDING` in CXXFLAGS if F12 hasn't added it yet).

## Done criteria

All assigned items DONE or explicitly deferred with a Status note; `make all`
green; store/sql/expr/interval test binaries run to completion (§39 KNOWN
FAILURE line is the only tolerated failure); one commit per item pushed to the
current branch (`cpp17-on-coro`) — do not push to master, do not open a PR
unless asked.
