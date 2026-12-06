#pragma once
// std::allocator-compatible adapter on top of ff_malloc / ff_free.
#include <cstddef>
#include <limits>
#include <new>

#include "forgealloc/allocator.hpp"

namespace forgealloc {

template <class T>
struct ForgeAllocator {
  using value_type = T;
  static_assert(alignof(T) <= 16, "ForgeAllocator guarantees only 16-byte alignment");

  ForgeAllocator() noexcept = default;
  template <class U>
  ForgeAllocator(const ForgeAllocator<U>&) noexcept {}

  [[nodiscard]] T* allocate(std::size_t n) {
    if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) throw std::bad_array_new_length();
    void* p = ff_malloc(n * sizeof(T));
    if (!p) throw std::bad_alloc();
    return static_cast<T*>(p);
  }

  void deallocate(T* p, std::size_t) noexcept { ff_free(p); }

  template <class U>
  bool operator==(const ForgeAllocator<U>&) const noexcept { return true; }
};

}  // namespace forgealloc
