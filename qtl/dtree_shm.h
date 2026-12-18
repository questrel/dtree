// dtree_shm.h: lets a dtree store live in a memory-mapped file, through questrel::shared_memory_allocator (the corrected copy).
// While an in_segment object exists, every operator new of this thread takes its memory from the mapped file (dtree_shm.cpp), so the
// tree's maps, vectors, sets and strings are built in the file itself. Nothing is converted when saving or opening.
#pragma once
#include "shared_memory_allocator.h"
#include <atomic>
#include <cstddef>
#include <iostream>
#include <string>
#include <utility>
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define DTREE_SHM_LSAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define DTREE_SHM_LSAN 1
#endif
#ifdef DTREE_SHM_LSAN
#include <sanitizer/lsan_interface.h>
#endif
namespace questrel {
struct segment {
    static inline shared_memory_allocator<char>* a = nullptr;                    // the mapped file, if any
    static inline bool read_only = false;
    static inline thread_local int depth = 0;
    static bool in_range(const void* p) { auto x = (size_t) p; return x >= 0x200000000000ULL && x < 0x400000000000ULL; } // new_file_address: 32 ranges of 1 TB
};
// LeakSanitizer does not scan mapped files: register the file's blocks, so objects that only the file points to are not reported as leaks
inline void register_with_leak_checker(shared_memory_allocator<char>* a) {
#ifdef DTREE_SHM_LSAN
    auto h = a->get_header(); const size_t n = sizeof(h->__free_list) / sizeof(h->__free_list[0]);
    for (size_t i = 0; i < n; i++) if (h->__free_list[i].__base) __lsan_register_root_region(h->__free_list[i].__base, size_t(1) << i);
#else
    (void) a;
#endif
}
struct in_segment {                                                                // scope: allocations go to the file (no effect without a writable file)
    bool on; in_segment() : on(segment::a && !segment::read_only) { if (on) ++segment::depth; }
    ~in_segment() { if (on) --segment::depth; } in_segment(const in_segment&) = delete;
};
}
namespace qtl {
// counted_ptr: what std::shared_ptr does for vertices, without its virtual table pointer, whose address changes from run to run.
template <class T> struct counted_box { std::atomic<long> n{1}; T v; template <class... A> counted_box(A&&... a) : v(std::forward<A>(a)...) {} };
template <class T> class counted_ptr {
    counted_box<T>* b = nullptr; void drop() { if (b && b->n.fetch_sub(1) == 1) delete b; b = nullptr; }
public:
    using element_type = T; counted_ptr() = default; counted_ptr(std::nullptr_t) {} explicit counted_ptr(counted_box<T>* x) : b(x) {}
    counted_ptr(const counted_ptr& o) : b(o.b) { if (b) b->n.fetch_add(1); } counted_ptr(counted_ptr&& o) noexcept : b(o.b) { o.b = nullptr; }
    counted_ptr& operator=(counted_ptr o) noexcept { std::swap(b, o.b); return *this; } ~counted_ptr() { drop(); }
    T* get() const { return b ? &b->v : nullptr; } T& operator*() const { return b->v; } T* operator->() const { return &b->v; }
    explicit operator bool() const { return b; } bool operator!() const { return !b; } long use_count() const { return b ? b->n.load() : 0; }
    bool operator==(const counted_ptr& o) const { return b == o.b; } bool operator==(std::nullptr_t) const { return !b; }
};
// A vertex is always stored, so it is copied (const A&, never moved: its parts may be in ordinary memory) into the file.
template <class T, class... A> counted_ptr<T> make_counted(const A&... a) { questrel::in_segment in_file; return counted_ptr<T>(new counted_box<T>(a...)); }
template <class T> std::ostream& operator<<(std::ostream& os, const counted_ptr<T>& p) { os << (const void*) p.get(); if (p) os << "->" << *p; return os; }
}
