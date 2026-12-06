// Tests for leak / double-free detection. Only meaningful in the debug library.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "forgealloc/allocator.hpp"
#include "harness.hpp"

using namespace forgealloc;

#if FORGEALLOC_DEBUG
namespace {
std::atomic<int> g_double{0}, g_invalid{0};
void test_handler(ErrorKind k, void*) { (k == ErrorKind::DoubleFree ? g_double : g_invalid).fetch_add(1); }
}  // namespace

FF_TEST(debug_detects_double_free) {
  ff_set_error_handler(test_handler);
  g_double = 0;
  g_invalid = 0;
  void* p = ff_malloc(48);
  ff_free(p);
  ff_free(p);  // second free must be reported and ignored
  FF_CHECK(g_double == 1);
  FF_CHECK(g_invalid == 0);
  ff_set_error_handler(nullptr);
}

FF_TEST(debug_detects_invalid_free) {
  ff_set_error_handler(test_handler);
  g_double = 0;
  g_invalid = 0;
  int on_stack = 0;
  ff_free(&on_stack);
  void* foreign = std::malloc(32);  // allocated by glibc, not by us
  ff_free(foreign);
  std::free(foreign);
  FF_CHECK(g_invalid == 2);
  FF_CHECK(g_double == 0);
  ff_set_error_handler(nullptr);
}

FF_TEST(debug_detects_double_free_of_large_block) {
  ff_set_error_handler(test_handler);
  g_double = 0;
  g_invalid = 0;
  void* p = ff_malloc(100000);
  ff_free(p);
  ff_free(p);
  FF_CHECK(g_double + g_invalid == 1);
  ff_set_error_handler(nullptr);
}

FF_TEST(debug_leak_accounting) {
  const std::size_t base = ff_debug_live_allocations();
  const std::size_t base_bytes = ff_debug_live_bytes();
  void* a = ff_malloc(10);
  void* b = ff_malloc(5000);
  void* c = ff_malloc(64);
  FF_CHECK(ff_debug_live_allocations() == base + 3);
  FF_CHECK(ff_debug_live_bytes() == base_bytes + 10 + 5000 + 64);
  std::fprintf(stderr, "    (the next 4 lines are the intentional leak report)\n");
  FF_CHECK(ff_debug_report_leaks() == base + 3);
  ff_free(a);
  ff_free(b);
  ff_free(c);
  FF_CHECK(ff_debug_live_allocations() == base);
  FF_CHECK(ff_debug_live_bytes() == base_bytes);
}

FF_TEST(debug_poisons_freed_memory) {
  auto* p = static_cast<unsigned char*>(ff_malloc(64));
  std::memset(p, 0x11, 64);
  ff_free(p);
  // First 8 bytes hold the free-list link; the rest is poisoned with 0xDD.
  bool poisoned = true;
  for (int i = 8; i < 64; ++i) poisoned = poisoned && p[i] == 0xDD;
  FF_CHECK(poisoned);
}

FF_TEST(debug_tracker_handles_many_allocations) {
  const std::size_t base = ff_debug_live_allocations();
  std::vector<void*> v;
  for (int i = 0; i < 60000; ++i) v.push_back(ff_malloc(16 + i % 200));  // forces table growth
  FF_CHECK(ff_debug_live_allocations() == base + 60000);
  for (void* p : v) ff_free(p);
  FF_CHECK(ff_debug_live_allocations() == base);
}
#endif
