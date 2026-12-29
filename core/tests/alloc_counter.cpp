#include "alloc_counter.h"

#include <cstdlib>
#include <new>

namespace {

thread_local long count = 0;

void* allocate(std::size_t size) {
    ++count;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}

}  // namespace

long allocationCount() noexcept { return count; }

// 配列版も置き換える。サニタイザーの既定は単体版を呼ばないため。
void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
