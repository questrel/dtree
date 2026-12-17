#!/bin/bash
# mapped/build.sh: builds mapped_test. Run from the repository root: bash mapped/build.sh, then ./mapped/mapped_test /tmp/dtree_test.map 20000
# Extra flags (for example a Boost include, or -include linux_compat.h on Linux) go in CXXFLAGS.
cd "$(dirname "$0")/.." || exit 1; CXX=${CXX:-clang++}
F="-std=c++20 -O2 -g -fsized-deallocation -iquote qtl -iquote . $CXXFLAGS"
$CXX $F -c -o mapped/dtree_shm.o qtl/dtree_shm.cpp && $CXX $F -o mapped/mapped_test mapped/mapped_test.cpp mapped/dtree_shm.o
