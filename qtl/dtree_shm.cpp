// dtree_shm.cpp: operator new and delete for a program whose dtree store may live in a mapped file (dtree_shm.h). Link once; compile everything
// with -fsized-deallocation, because the allocator needs a block's size to free it.
#include "dtree_shm.h"
#include <cstdlib>
#include <new>
using questrel::segment;
static void* get(std::size_t n) {
    if (segment::depth > 0) { int d = std::exchange(segment::depth, 0); void* p; try { p = segment::a->allocate(n); } catch (...) { segment::depth = d; throw; } segment::depth = d; if (!segment::in_range(p)) throw std::bad_alloc(); return p; }
    if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc();
}
static void put(void* p, std::size_t n) noexcept { if (!segment::in_range(p)) std::free(p); else if (n && segment::a && !segment::read_only) segment::a->deallocate((char*) p, n); }
void* operator new(std::size_t n) { return get(n); }
void* operator new[](std::size_t n) { return get(n); }
void operator delete(void* p) noexcept { put(p, 0); }
void operator delete[](void* p) noexcept { put(p, 0); }
void operator delete(void* p, std::size_t n) noexcept { put(p, n); }
void operator delete[](void* p, std::size_t n) noexcept { put(p, n); }
