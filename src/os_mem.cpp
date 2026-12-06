#include <sys/mman.h>

#include "internal.hpp"

namespace forgealloc::detail {

void* os_alloc(std::size_t bytes) noexcept {
  void* p = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}

void os_free(void* p, std::size_t bytes) noexcept { ::munmap(p, bytes); }

}  // namespace forgealloc::detail
