#include <algorithm>
#include <cstdint>
#include <cstring>
#include <random>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "forgealloc/allocator.hpp"
#include "harness.hpp"

using namespace forgealloc;

FF_TEST(alignment_and_writability) {
  std::vector<std::size_t> sizes = {1, 15, 16, 17, 127, 128, 129, 1023, 1024, 1025, 2047, 2048, 2049, 4096};
  for (std::size_t s = 0; s <= 300; ++s) sizes.push_back(s);
  for (std::size_t sz : sizes) {
    void* p = ff_malloc(sz);
    FF_CHECK(p != nullptr);
    FF_CHECK(reinterpret_cast<std::uintptr_t>(p) % 16 == 0);
    if (p) std::memset(p, 0xAB, sz);
    ff_free(p);
  }
}

FF_TEST(zero_size_and_null) {
  void* a = ff_malloc(0);
  void* b = ff_malloc(0);
  FF_CHECK(a != nullptr && b != nullptr && a != b);
  ff_free(a);
  ff_free(b);
  ff_free(nullptr);  // must be a no-op
}

FF_TEST(blocks_do_not_overlap) {
  std::mt19937 rng(1);
  std::vector<std::pair<std::uintptr_t, std::size_t>> v;
  for (int i = 0; i < 3000; ++i) {
    std::size_t n = 1 + rng() % 3000;
    void* p = ff_malloc(n);
    FF_CHECK(p != nullptr);
    std::memset(p, 0x5A, n);
    v.emplace_back(reinterpret_cast<std::uintptr_t>(p), n);
  }
  std::sort(v.begin(), v.end());
  for (std::size_t i = 0; i + 1 < v.size(); ++i) FF_CHECK(v[i].first + v[i].second <= v[i + 1].first);
  for (auto& e : v) ff_free(reinterpret_cast<void*>(e.first));
}

FF_TEST(freed_blocks_are_reused) {
  // Run on a fresh thread so its cache starts empty.
  std::thread([] {
    std::set<void*> first;
    std::vector<void*> ptrs;
    for (int i = 0; i < 100; ++i) ptrs.push_back(ff_malloc(1000));
    first.insert(ptrs.begin(), ptrs.end());
    for (void* p : ptrs) ff_free(p);
    ptrs.clear();
    int reused = 0;
    for (int i = 0; i < 100; ++i) {
      void* p = ff_malloc(1000);
      ptrs.push_back(p);
      reused += first.count(p) ? 1 : 0;
    }
    FF_CHECK(reused >= 50);
    for (void* p : ptrs) ff_free(p);
  }).join();
}

FF_TEST(random_alloc_free_fuzz) {
  struct Live {
    unsigned char* p;
    std::size_t n;
    unsigned char tag;
  };
  std::vector<Live> live;
  std::mt19937_64 rng(42);
  auto verify = [](const Live& l) {
    for (std::size_t i = 0; i < l.n; ++i)
      if (l.p[i] != l.tag) {
        FF_CHECK(false && "memory corruption detected");
        return;
      }
  };
  for (int i = 0; i < 200000; ++i) {
    if (live.empty() || ((rng() & 1) && live.size() < 2000)) {
      std::size_t n = 1 + rng() % ((rng() % 16 == 0) ? 5000 : 600);
      auto* p = static_cast<unsigned char*>(ff_malloc(n));
      FF_CHECK(p != nullptr);
      auto tag = static_cast<unsigned char>(rng());
      std::memset(p, tag, n);
      live.push_back({p, n, tag});
    } else {
      std::size_t idx = rng() % live.size();
      verify(live[idx]);
      ff_free(live[idx].p);
      live[idx] = live.back();
      live.pop_back();
    }
  }
  for (auto& l : live) {
    verify(l);
    ff_free(l.p);
  }
}

FF_TEST(large_allocations_roundtrip) {
  for (std::size_t sz : {std::size_t(2049), std::size_t(4096), std::size_t(100000), std::size_t(1) << 20,
                         std::size_t(10) << 20}) {
    auto* p = static_cast<unsigned char*>(ff_malloc(sz));
    FF_CHECK(p != nullptr);
    FF_CHECK(reinterpret_cast<std::uintptr_t>(p) % 16 == 0);
    std::memset(p, 0x7E, sz);
    FF_CHECK(p[sz - 1] == 0x7E);
    ff_free(p);
  }
}

FF_TEST(absurd_sizes_return_null) {
  FF_CHECK(ff_malloc(SIZE_MAX) == nullptr);
  FF_CHECK(ff_malloc(std::size_t(1) << 62) == nullptr);
}
