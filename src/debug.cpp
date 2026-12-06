// Leak / double-free / invalid-free detection. Compiled in two modes:
//  - FORGEALLOC_DEBUG=1 : full tracking (forgealloc_debug library)
//  - otherwise          : no-op stubs (forgealloc library)
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "internal.hpp"

namespace forgealloc {

#if FORGEALLOC_DEBUG

namespace detail {
namespace {

// The tracker must never allocate through ff_malloc (infinite recursion), so its
// tables live in memory obtained directly from mmap.
struct Entry {
  void* ptr;  // nullptr = empty, kTomb = deleted
  std::size_t size;
  void* caller;
};
void* const kTomb = reinterpret_cast<void*>(1);

struct Span {
  char* base;
  std::size_t len;
};

struct Registry {
  std::mutex mu;
  // live-allocation hash table (open addressing, linear probing)
  Entry* table = nullptr;
  std::size_t cap = 0, live = 0, tombs = 0, live_bytes = 0;
  // every span we ever carved, so a bad pointer can be classified safely
  Span* spans = nullptr;
  std::size_t span_cap = 0, span_n = 0;
  bool atexit_registered = false;
};
constinit Registry g_reg;

std::atomic<ErrorHandler> g_handler{nullptr};

[[noreturn]] void fatal(const char* msg) {
  std::fprintf(stderr, "ForgeAlloc: fatal: %s\n", msg);
  std::abort();
}

std::size_t slot_of(void* p, std::size_t mask) noexcept {
  std::uint64_t x = reinterpret_cast<std::uintptr_t>(p) >> 4;
  x *= 0x9E3779B97F4A7C15ull;
  return static_cast<std::size_t>(x >> 32) & mask;
}

void insert_raw(Entry* table, std::size_t cap, const Entry& e) noexcept {
  const std::size_t mask = cap - 1;
  std::size_t i = slot_of(e.ptr, mask);
  while (table[i].ptr != nullptr && table[i].ptr != kTomb) i = (i + 1) & mask;
  table[i] = e;
}

void rehash(Registry& r, std::size_t newcap) {
  auto* nt = static_cast<Entry*>(os_alloc(newcap * sizeof(Entry)));  // zero-filled
  if (!nt) fatal("out of memory in leak tracker");
  for (std::size_t i = 0; i < r.cap; ++i)
    if (r.table[i].ptr != nullptr && r.table[i].ptr != kTomb) insert_raw(nt, newcap, r.table[i]);
  if (r.table) os_free(r.table, r.cap * sizeof(Entry));
  r.table = nt;
  r.cap = newcap;
  r.tombs = 0;
}

void atexit_report() { ff_debug_report_leaks(); }

bool span_contains(const Registry& r, void* user) noexcept {
  auto* p = static_cast<char*>(user);
  for (std::size_t i = 0; i < r.span_n; ++i)
    if (p >= r.spans[i].base + sizeof(Header) && p < r.spans[i].base + r.spans[i].len) return true;
  return false;
}

void report_error(ErrorKind kind, void* p) {
  if (ErrorHandler h = g_handler.load()) {
    h(kind, p);
    return;
  }
  std::fprintf(stderr, "ForgeAlloc: %s detected on pointer %p\n",
               kind == ErrorKind::DoubleFree ? "DOUBLE FREE" : "INVALID FREE", p);
  std::abort();
}

}  // namespace

void debug_register_span(void* base, std::size_t len) noexcept {
  std::lock_guard<std::mutex> lock(g_reg.mu);
  Registry& r = g_reg;
  if (r.span_n == r.span_cap) {
    const std::size_t ncap = r.span_cap ? r.span_cap * 2 : 256;
    auto* ns = static_cast<Span*>(os_alloc(ncap * sizeof(Span)));
    if (!ns) fatal("out of memory in span tracker");
    if (r.spans) {
      std::memcpy(ns, r.spans, r.span_n * sizeof(Span));
      os_free(r.spans, r.span_cap * sizeof(Span));
    }
    r.spans = ns;
    r.span_cap = ncap;
  }
  r.spans[r.span_n++] = Span{static_cast<char*>(base), len};
}

void debug_on_alloc(void* user, std::size_t size, void* caller) noexcept {
  header_of(user)->magic = kAllocMagic;
  std::lock_guard<std::mutex> lock(g_reg.mu);
  Registry& r = g_reg;
  if (r.cap == 0) {
    rehash(r, 1u << 14);
  } else if ((r.live + r.tombs + 1) * 10 > r.cap * 7) {
    rehash(r, (r.live + 1) * 10 > r.cap * 4 ? r.cap * 2 : r.cap);  // grow, or just purge tombstones
  }
  insert_raw(r.table, r.cap, Entry{user, size, caller});
  ++r.live;
  r.live_bytes += size;
  if (!r.atexit_registered) {
    r.atexit_registered = true;
    std::atexit(&atexit_report);
  }
}

bool debug_on_free(void* user) noexcept {
  std::size_t size = 0;
  bool found = false;
  ErrorKind kind = ErrorKind::InvalidFree;
  {
    std::lock_guard<std::mutex> lock(g_reg.mu);
    Registry& r = g_reg;
    if (r.cap) {
      const std::size_t mask = r.cap - 1;
      for (std::size_t i = slot_of(user, mask); r.table[i].ptr != nullptr; i = (i + 1) & mask) {
        if (r.table[i].ptr == user) {
          size = r.table[i].size;
          r.table[i].ptr = kTomb;
          --r.live;
          ++r.tombs;
          r.live_bytes -= size;
          found = true;
          break;
        }
      }
    }
    // Not a live allocation. If it points into one of our spans (never unmapped, so
    // the header is safe to read) and the header says "freed" => double free.
    // Anything else (stack/glibc pointers, already-unmapped large blocks) => invalid free.
    if (!found && span_contains(r, user) && header_of(user)->magic == kFreedMagic)
      kind = ErrorKind::DoubleFree;
  }
  if (!found) {
    report_error(kind, user);
    return false;
  }
  Header* h = header_of(user);
  h->magic = kFreedMagic;
  if (h->cls != kLargeClass) std::memset(user, 0xDD, size);  // poison to expose use-after-free
  return true;
}

}  // namespace detail

ErrorHandler ff_set_error_handler(ErrorHandler handler) noexcept {
  return detail::g_handler.exchange(handler);
}

std::size_t ff_debug_live_allocations() noexcept {
  std::lock_guard<std::mutex> lock(detail::g_reg.mu);
  return detail::g_reg.live;
}

std::size_t ff_debug_live_bytes() noexcept {
  std::lock_guard<std::mutex> lock(detail::g_reg.mu);
  return detail::g_reg.live_bytes;
}

std::size_t ff_debug_report_leaks() noexcept {
  using namespace detail;
  std::lock_guard<std::mutex> lock(g_reg.mu);
  Registry& r = g_reg;
  if (r.live == 0) return 0;
  std::fprintf(stderr, "ForgeAlloc: %zu leaked allocation(s), %zu bytes total\n", r.live,
               r.live_bytes);
  constexpr std::size_t kMaxShown = 20;
  std::size_t shown = 0;
  for (std::size_t i = 0; i < r.cap && shown < kMaxShown; ++i) {
    const Entry& e = r.table[i];
    if (e.ptr == nullptr || e.ptr == kTomb) continue;
    std::fprintf(stderr, "  leak: %p  %zu bytes  allocated from %p\n", e.ptr, e.size, e.caller);
    ++shown;
  }
  if (r.live > shown) std::fprintf(stderr, "  ... and %zu more\n", r.live - shown);
  return r.live;
}

#else  // !FORGEALLOC_DEBUG : stubs so the API links in the fast library too

ErrorHandler ff_set_error_handler(ErrorHandler) noexcept { return nullptr; }
std::size_t ff_debug_live_allocations() noexcept { return 0; }
std::size_t ff_debug_live_bytes() noexcept { return 0; }
std::size_t ff_debug_report_leaks() noexcept { return 0; }

#endif

}  // namespace forgealloc
