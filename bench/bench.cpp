// ForgeAlloc vs glibc malloc benchmark. Prints CSV to stdout.
//   ./ff_bench [--ops N] [--reps R] [--max-threads T]
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "forgealloc/allocator.hpp"
#include "forgealloc/stl_allocator.hpp"

// ---- Allocator adapters ----
struct Glibc {
  static constexpr const char* kName = "glibc";
  static void* alloc(std::size_t n) { return std::malloc(n); }
  static void release(void* p) { std::free(p); }
  template <class T>
  using StlAlloc = std::allocator<T>;
};
struct Forge {
  static constexpr const char* kName = "forgealloc";
  static void* alloc(std::size_t n) { return forgealloc::ff_malloc(n); }
  static void release(void* p) { forgealloc::ff_free(p); }
  template <class T>
  using StlAlloc = forgealloc::ForgeAllocator<T>;
};

static inline void touch(void* p) { *static_cast<volatile char*>(p) = 1; }

// Runs fn(thread_id) on n threads released simultaneously; returns elapsed seconds.
template <class Fn>
static double run_threads(int n, Fn fn) {
  std::atomic<int> ready{0};
  std::atomic<bool> go{false};
  std::vector<std::thread> ts;
  for (int t = 0; t < n; ++t)
    ts.emplace_back([&, t] {
      ready.fetch_add(1);
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      fn(t);
    });
  while (ready.load() < n) std::this_thread::yield();
  const auto t0 = std::chrono::steady_clock::now();
  go.store(true, std::memory_order_release);
  for (auto& th : ts) th.join();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// ---- Workloads: each returns elapsed seconds ----

// 1. Small objects (16-256 B), short lifetimes (ring of 64).
template <class A>
double wl_small(int n, std::size_t ops) {
  return run_threads(n, [ops](int tid) {
    std::mt19937 rng(tid + 1);
    void* ring[64] = {};
    for (std::size_t i = 0; i < ops; ++i) {
      void*& slot = ring[i & 63];
      if (slot) A::release(slot);
      slot = A::alloc(16 + rng() % 241);
      touch(slot);
    }
    for (void* p : ring)
      if (p) A::release(p);
  });
}

// 2. Mixed sizes 16 B - 2 KB with random lifetimes (1024 slots).
template <class A>
double wl_mixed(int n, std::size_t ops) {
  return run_threads(n, [ops](int tid) {
    std::mt19937 rng(tid + 1);
    std::vector<void*> slots(1024, nullptr);
    for (std::size_t i = 0; i < ops; ++i) {
      void*& s = slots[rng() % 1024];
      if (s) {
        A::release(s);
        s = nullptr;
      } else {
        s = A::alloc(16 + rng() % (rng() % 4 == 0 ? 2033 : 241));
        touch(s);
      }
    }
    for (void* p : slots)
      if (p) A::release(p);
  });
}

// 3. Cross-thread: thread i allocates, thread (i+1)%n frees.
template <class A>
double wl_cross(int n, std::size_t ops) {
  struct Inbox {
    std::mutex mu;
    std::vector<void*> items;
  };
  std::vector<Inbox> boxes(n);
  double secs = run_threads(n, [&boxes, n, ops](int tid) {
    Inbox& mine = boxes[tid];
    Inbox& next = boxes[(tid + 1) % n];
    std::mt19937 rng(tid + 1);
    std::vector<void*> tmp;
    for (std::size_t i = 0; i < ops; ++i) {
      void* p = A::alloc(16 + rng() % 241);
      touch(p);
      {
        std::lock_guard<std::mutex> lk(next.mu);
        next.items.push_back(p);
      }
      if ((i & 15) == 15) {
        {
          std::lock_guard<std::mutex> lk(mine.mu);
          tmp.swap(mine.items);
        }
        for (void* q : tmp) A::release(q);
        tmp.clear();
      }
    }
  });
  for (auto& b : boxes)
    for (void* p : b.items) A::release(p);
  return secs;
}

// 4. STL containers: build and tear down a vector + list per iteration.
template <class A>
double wl_stl(int n, std::size_t ops) {
  return run_threads(n, [ops](int tid) {
    using VI = std::vector<int, typename A::template StlAlloc<int>>;
    using LI = std::list<int, typename A::template StlAlloc<int>>;
    volatile int sink = 0;
    for (std::size_t i = 0; i < ops; ++i) {
      VI v;
      for (int j = 0; j < 128; ++j) v.push_back(j + tid);
      LI l;
      for (int j = 0; j < 32; ++j) l.push_back(j);
      sink = sink + v.back() + l.front();
    }
  });
}

template <class A>
double run_workload(const std::string& w, int n, std::size_t ops) {
  if (w == "small") return wl_small<A>(n, ops);
  if (w == "mixed") return wl_mixed<A>(n, ops);
  if (w == "cross_thread") return wl_cross<A>(n, ops);
  return wl_stl<A>(n, ops);
}

template <class A>
void bench_one(const std::string& w, int n, std::size_t ops, int reps) {
  run_workload<A>(w, n, ops / 10 + 1);  // warm-up
  std::vector<double> t;
  for (int r = 0; r < reps; ++r) t.push_back(run_workload<A>(w, n, ops));
  std::sort(t.begin(), t.end());
  const double med = t[t.size() / 2];
  const double total_ops = static_cast<double>(n) * static_cast<double>(ops);
  std::printf("%s,%s,%d,%.0f,%.2f\n", w.c_str(), A::kName, n, total_ops / med, med * 1000.0);
  std::fflush(stdout);
}

int main(int argc, char** argv) {
  std::size_t ops = 1000000;
  int reps = 5, max_threads = 8;
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--ops")) ops = std::strtoull(argv[i + 1], nullptr, 10);
    else if (!std::strcmp(argv[i], "--reps")) reps = std::atoi(argv[i + 1]);
    else if (!std::strcmp(argv[i], "--max-threads")) max_threads = std::atoi(argv[i + 1]);
  }
  std::printf("workload,allocator,threads,ops_per_sec,median_ms\n");
  const char* workloads[] = {"small", "mixed", "cross_thread", "stl_containers"};
  for (const char* w : workloads) {
    // stl workload does ~160 allocations per iteration, so run fewer iterations.
    const std::size_t wops = std::string(w) == "stl_containers" ? ops / 20 : ops;
    for (int n : {1, 2, 4, 8}) {
      if (n > max_threads) continue;
      bench_one<Glibc>(w, n, wops, reps);
      bench_one<Forge>(w, n, wops, reps);
    }
  }
  return 0;
}
