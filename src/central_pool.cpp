#include <mutex>

#include "internal.hpp"

namespace forgealloc::detail {
namespace {

// One lock + free list per size class; cache-line aligned to avoid false sharing.
struct alignas(64) CentralList {
  std::mutex mu;
  FreeNode* head = nullptr;
};
CentralList g_lists[kNumClasses];

// Caller holds the list lock. Maps a span and threads its blocks onto the list.
bool carve_span(unsigned cls, CentralList& list) noexcept {
  auto* base = static_cast<std::byte*>(os_alloc(kSpanSize));
  if (!base) return false;
  const std::size_t bsz = block_size(cls);
  const std::size_t n = kSpanSize / bsz;
  FreeNode* head = nullptr;
  for (std::size_t i = n; i-- > 0;) {  // reverse so the list is in address order
    auto* h = reinterpret_cast<Header*>(base + i * bsz);
    h->magic = kFreedMagic;
    h->cls = cls;
    h->mapped = 0;
    auto* node = reinterpret_cast<FreeNode*>(h + 1);
    node->next = head;
    head = node;
  }
  list.head = head;
#if FORGEALLOC_DEBUG
  debug_register_span(base, kSpanSize);
#endif
  return true;
}

}  // namespace

FreeNode* central_fetch(unsigned cls, unsigned want, unsigned* got) noexcept {
  CentralList& list = g_lists[cls];
  std::lock_guard<std::mutex> lock(list.mu);
  if (!list.head && !carve_span(cls, list)) return nullptr;
  FreeNode* first = list.head;
  FreeNode* last = first;
  unsigned n = 1;
  while (n < want && last->next) {
    last = last->next;
    ++n;
  }
  list.head = last->next;
  last->next = nullptr;
  *got = n;
  return first;
}

void central_release(unsigned cls, FreeNode* first, FreeNode* last) noexcept {
  CentralList& list = g_lists[cls];
  std::lock_guard<std::mutex> lock(list.mu);
  last->next = list.head;
  list.head = first;
}

}  // namespace forgealloc::detail
