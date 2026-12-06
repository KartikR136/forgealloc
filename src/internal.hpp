#pragma once
// Internal definitions shared by the allocator's translation units.
#include <cstddef>
#include <cstdint>
#include <iterator>

#include "forgealloc/allocator.hpp"

namespace forgealloc::detail {

inline constexpr std::size_t kPageSize = 4096;
inline constexpr std::size_t kSpanSize = 64 * 1024;  // bytes mmap'd per refill of a size class
inline constexpr std::size_t kMaxSmall = 2048;       // above this: direct mmap/munmap
inline constexpr unsigned kBatch = 32;               // blocks moved central -> thread cache
inline constexpr unsigned kMaxCache = 128;           // thread cache flushes above this per class

inline constexpr std::uint32_t kFreedMagic = 0xF3EEF3EEu;
inline constexpr std::uint32_t kAllocMagic = 0xA110CA7Eu;
inline constexpr std::uint32_t kLargeClass = 0xFFFFFFFFu;

// 16-byte header in front of every block; keeps user pointers 16-byte aligned.
struct alignas(16) Header {
  std::uint32_t magic;   // kAllocMagic / kFreedMagic (maintained in debug builds)
  std::uint32_t cls;     // size-class index, or kLargeClass
  std::uint64_t mapped;  // large blocks: total mmap'd bytes (needed for munmap)
};
static_assert(sizeof(Header) == 16);

// A free block stores its "next" pointer in the first bytes of its payload.
struct FreeNode {
  FreeNode* next;
};

// ---- Size classes (payload bytes) ----
inline constexpr std::size_t kClassPayload[] = {
    16,  32,  48,  64,  80,  96,  112, 128,   // step 16
    160, 192, 224, 256,                       // step 32
    320, 384, 448, 512,                       // step 64
    640, 768, 896, 1024,                      // step 128
    1280, 1536, 1792, 2048};                  // step 256
inline constexpr unsigned kNumClasses = static_cast<unsigned>(std::size(kClassPayload));

struct SizeTable {
  std::uint8_t idx[kMaxSmall / 16 + 1];
};
constexpr SizeTable make_size_table() {
  SizeTable t{};
  unsigned c = 0;
  for (std::size_t i = 0; i <= kMaxSmall / 16; ++i) {
    while (kClassPayload[c] < i * 16) ++c;
    t.idx[i] = static_cast<std::uint8_t>(c);
  }
  return t;
}
inline constexpr SizeTable kSizeTable = make_size_table();

// size must be <= kMaxSmall.
inline unsigned size_to_class(std::size_t size) noexcept { return kSizeTable.idx[(size + 15) >> 4]; }
inline std::size_t block_size(unsigned cls) noexcept { return kClassPayload[cls] + sizeof(Header); }
inline Header* header_of(void* user) noexcept { return static_cast<Header*>(user) - 1; }

// ---- OS memory (os_mem.cpp) ----
void* os_alloc(std::size_t bytes) noexcept;          // mmap; nullptr on failure
void os_free(void* p, std::size_t bytes) noexcept;   // munmap

// ---- Central pool (central_pool.cpp) ----
// Detach up to `want` blocks (carving a fresh span if the pool is empty).
// Returns a nullptr-terminated list, `*got` = its length; nullptr on out-of-memory.
FreeNode* central_fetch(unsigned cls, unsigned want, unsigned* got) noexcept;
// Return a nullptr-terminated list [first..last] to the pool.
void central_release(unsigned cls, FreeNode* first, FreeNode* last) noexcept;

#if FORGEALLOC_DEBUG
// ---- Debug hooks (debug.cpp) ----
void debug_register_span(void* base, std::size_t len) noexcept;
void debug_on_alloc(void* user, std::size_t size, void* caller) noexcept;
bool debug_on_free(void* user) noexcept;  // false => bad free, must be ignored
#endif

}  // namespace forgealloc::detail
