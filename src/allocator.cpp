#include "internal.hpp"

namespace forgealloc {
namespace detail {
namespace {

// ---------------- Thread cache ----------------
// Per-thread free lists, one per size class. The fast path never takes a lock.
thread_local bool t_dead = false;  // trivially destructible: stays valid during thread teardown

struct ThreadCache {
  FreeNode* head[kNumClasses] = {};
  unsigned count[kNumClasses] = {};
  ~ThreadCache();
};

// Move the first n blocks of this cache's list for `cls` to the central pool.
void release_n(ThreadCache& tc, unsigned cls, unsigned n) noexcept {
  FreeNode* first = tc.head[cls];
  FreeNode* last = first;
  for (unsigned i = 1; i < n; ++i) last = last->next;
  tc.head[cls] = last->next;
  last->next = nullptr;
  tc.count[cls] -= n;
  central_release(cls, first, last);
}

ThreadCache::~ThreadCache() {
  for (unsigned c = 0; c < kNumClasses; ++c)
    if (count[c]) release_n(*this, c, count[c]);
  t_dead = true;  // later frees on this thread go straight to the central pool
}

thread_local ThreadCache t_cache;

inline ThreadCache* get_cache() noexcept { return t_dead ? nullptr : &t_cache; }

// ---------------- Small / large paths ----------------
void* alloc_small(std::size_t size) noexcept {
  const unsigned cls = size_to_class(size);
  unsigned got = 0;
  ThreadCache* tc = get_cache();
  if (!tc) return central_fetch(cls, 1, &got);

  FreeNode* n = tc->head[cls];
  if (n) {
    tc->head[cls] = n->next;
    --tc->count[cls];
    return n;
  }
  n = central_fetch(cls, kBatch, &got);  // refill
  if (!n) return nullptr;
  tc->head[cls] = n->next;
  tc->count[cls] = got - 1;
  return n;
}

void* alloc_large(std::size_t size) noexcept {
  if (size > SIZE_MAX - sizeof(Header) - kPageSize) return nullptr;
  const std::size_t total = (size + sizeof(Header) + kPageSize - 1) & ~(kPageSize - 1);
  void* base = os_alloc(total);
  if (!base) return nullptr;
  auto* h = static_cast<Header*>(base);
  h->magic = kFreedMagic;
  h->cls = kLargeClass;
  h->mapped = total;
  return h + 1;
}

}  // namespace
}  // namespace detail

// ---------------- Public API ----------------
[[gnu::noinline]] void* ff_malloc(std::size_t size) noexcept {
  void* p = size > detail::kMaxSmall ? detail::alloc_large(size) : detail::alloc_small(size);
#if FORGEALLOC_DEBUG
  if (p) detail::debug_on_alloc(p, size, __builtin_return_address(0));
#endif
  return p;
}

void ff_free(void* ptr) noexcept {
  using namespace detail;
  if (!ptr) return;
#if FORGEALLOC_DEBUG
  if (!debug_on_free(ptr)) return;
#endif
  Header* h = header_of(ptr);
  if (h->cls == kLargeClass) {
    os_free(h, h->mapped);
    return;
  }
  const unsigned cls = h->cls;
  auto* node = static_cast<FreeNode*>(ptr);
  ThreadCache* tc = get_cache();
  if (!tc) {
    node->next = nullptr;
    central_release(cls, node, node);
    return;
  }
  node->next = tc->head[cls];
  tc->head[cls] = node;
  if (++tc->count[cls] > kMaxCache) release_n(*tc, cls, kMaxCache / 2);
}

}  // namespace forgealloc
