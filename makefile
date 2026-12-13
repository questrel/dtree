# dtree Makefile - C++20 with std::coroutine
# All 8 tests build successfully!

CXX := $(shell which clang++ 2>/dev/null || which g++ 2>/dev/null || echo clang++)
CXXSTD ?= -std=c++20
CXXFLAGS := $(CXXSTD) -fno-omit-frame-pointer

# Boost include (if needed)
ifneq ($(wildcard /opt/homebrew/include/boost/version.hpp),)
  CXXFLAGS += -I/opt/homebrew/include
endif

# LLVM include (if needed)
ifneq ($(wildcard /opt/homebrew/opt/llvm/include/c++/v1),)
  CXXFLAGS += -isystem/opt/homebrew/opt/llvm/include/c++/v1
endif

ERROR_LEVEL := -1
FXX := $(CXX)
FUZZ := afl-fuzz
FENV := AFL_NO_ARITH=1 AFL_EXIT_WHEN_DONE=1 AFL_HANG_TMOUT=100
FDIR := fuzz
SPLIT := perl -pe 'BEGIN{$$a="aa"}open STDOUT,">$$ARGV[0]".$$a++;END{}' -

# Recipes pipe into tee, which would otherwise hide a compiler or test failure.
# bash for pipefail / PIPESTATUS (no .SHELLFLAGS in GNU Make 3.81).
SHELL := /bin/bash
# $(COMPILE) removes the old binary first, so a failed build cannot leave a
# stale one behind to be tested.
COMPILE = set -o pipefail; rm -f $@;

.SECONDARY:
.SUFFIXES:

all: out.test.out string.test.out container.test.out number.test.out interval.test.out expr.test.out sql.test.out store.test.out

# Build all 8 targets and replay a shuffled fuzz corpus through each,
# logging the run. Corpus files are seeded/generated under $(FDIR)/%.in/
# (see the $(FDIR)/%.in/aa rule below); store's corpus includes the
# checked-in fuzz/store.in/cut seed.
tests: out.test.log string.test.log container.test.log number.test.log interval.test.log expr.test.log sql.test.log store.test.log

# check: manifest-driven smoke test. tests-manifest lists "<name> <exit-code>"
# pairs, one per line; each name must have a %.test.out rule (built via the
# generic pattern rule below, or a dedicated rule such as re_interval's).
# check depends on every listed binary as a normal make prerequisite, so
# deleting one causes it to be rebuilt; a manifest entry with no matching
# rule makes `make check` fail loudly at prerequisite-resolution time
# ("No rule to make target ..."), before any recipe runs.
CHECK_NAMES := $(shell cut -d' ' -f1 tests-manifest)

check: $(addsuffix .test.out,$(CHECK_NAMES))
	@fail=0; \
	while read -r name code; do \
	  [ -z "$$name" ] && continue; \
	  bin="$$name.test.out"; \
	  ./$$bin < /dev/null > /dev/null 2>&1; \
	  actual=$$?; \
	  if [ "$$actual" != "$$code" ]; then \
	    echo "check: FAIL $$name expected exit $$code got $$actual" >&2; \
	    fail=1; \
	  else \
	    echo "check: OK $$name (exit $$code)"; \
	  fi; \
	done < tests-manifest; \
	if [ $$fail -ne 0 ]; then echo "check: FAILED"; exit 1; fi
	$(MAKE) tests
	@echo "check: PASSED"

%.test.log: %.test.out $(FDIR)/%.in/aa
	perl -MList::Util=shuffle -e 'print shuffle <>' $(FDIR)/$(*F).in/* | tee $(*F).test.in | ./$(*F).test.out 2>&1 | tee $@.part; \
	got=$${PIPESTATUS[2]}; want=$$(awk -v n=$(*F) '$$1==n{print $$2}' tests-manifest); \
	if [ $$got != $${want:-0} ]; then echo "$(*F): exit $$got, expected $${want:-0} (output in $@.part)" >&2; rm -f $@; exit 1; fi; \
	mv $@.part $@

# Auto-deps: compiler-generated header dependencies replace hand-maintained
# per-target prerequisite lists (which drifted / were dropped). Each recipe
# below writes a target-specific .d file (-MF $@.d, -MT $@ so the recorded
# target name matches the actual make target rather than the shared
# test.cpp), and -include $(wildcard *.d) at the bottom feeds them back in.
%.test.out: qtl/%.h qtl/out.h qtl/string.h
	mkdir -p compiles
	$(COMPILE) $(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -o $@ -g3 -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).make.log

# Sanitizer builds
%.asan.test.out: qtl/%.h qtl/out.h qtl/string.h
	$(COMPILE) $(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -fsanitize=address -o $@ -g3 -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).asan.make.log

%.ubsan.test.out: qtl/%.h qtl/out.h qtl/string.h
	$(COMPILE) $(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -fsanitize=undefined -o $@ -g3 -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).ubsan.make.log

%.san.test.out: qtl/%.h qtl/out.h qtl/string.h
	$(COMPILE) $(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -fsanitize=address,undefined -o $@ -g3 -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).san.make.log

# Fuzzing builds (uses CXX with -fsanitize=fuzzer if available, otherwise regular build)
%.fuzz.out: qtl/%.h qtl/out.h qtl/string.h
	mkdir -p $(FDIR)
	@$(COMPILE) if command -v afl-clang++ >/dev/null 2>&1; then \
		afl-clang++ $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -o $@ -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).fuzz.make.log; \
	else \
		$(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -fsanitize=fuzzer-no-link -o $@ -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).fuzz.make.log || \
		$(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -o $@ -DTEST_H='"'$<'"' test.cpp 2>&1 | tee ./$(*F).fuzz.make.log; \
	fi

# Corpus seed: run the test binary's own "fuzz" argv mode (store.h emits a
# small alphabet; other headers without that branch just hit cin EOF
# immediately since stdin is /dev/null here) and split its output into
# per-line corpus files. fuzz/store.in/cut (restored from upstream) is a
# hand-picked seed that sits alongside these generated files.
$(FDIR)/%.in/aa: %.test.out
	mkdir -p $(FDIR)/$(*F).in/ && ./$(*F).test.out fuzz < /dev/null | $(SPLIT) $(FDIR)/$(*F).in/

%.out: %.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -o $@ -g3 $<

# re_interval (Phase2 A3): standalone self-contained test, not a qtl/%.h
# top-level-TU test -- compiles re_and/re_interval_test.cpp directly.
re_interval.test.out: re_and/re_interval_test.cpp re_and/re_interval.h
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $@.d -MT $@ -o $@ -g3 $<

cleanlog:
	rm -f *.{test,error}.log

clean: cleanlog
	rm -f *.out *.d
	rm -rf compiles $(FDIR)

info:
	@echo "CXX: $(CXX)"
	@echo "CXXFLAGS: $(CXXFLAGS)"
	@echo ""
	@echo "All 8 tests should build successfully!"

help:
	@echo "Targets:"
	@echo "  all              - Build all 8 tests"
	@echo "  tests            - Build all 8 tests and replay a fuzz corpus through each (%.test.log)"
	@echo "  *.test.out       - Build specific test"
	@echo "  *.test.log       - Replay a shuffled fuzz corpus through a test binary"
	@echo "  *.asan.test.out  - Build with AddressSanitizer"
	@echo "  *.ubsan.test.out - Build with UBSan"
	@echo "  *.san.test.out   - Build with all sanitizers"
	@echo "  *.fuzz.out       - Build for fuzzing (needs afl-fuzz or libFuzzer)"
	@echo "  clean            - Remove build artifacts"
	@echo ""
	@echo "CXXSTD defaults to -std=c++20; override e.g. 'make CXXSTD=-std=c++17'"
	@echo "for the old C++17 toolchain path (see TOOLCHAIN_ISSUES.md)."

-include $(wildcard *.d)

.PHONY: all tests check clean cleanlog info help
