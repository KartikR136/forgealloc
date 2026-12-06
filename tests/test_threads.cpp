#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#include "forgealloc/allocator.hpp"
#include "harness.hpp"

using namespace forgealloc;

namespace {
// Cheap check: first, middle and last byte.
bool pattern_ok(const unsigned char* p, std::size_t n, unsigned char tag) {
  return p[0] == tag && p[n / 2] == tag && p[n - 1] == tag;
}
}  // namespace

FF_TEST(threads_independent_alloc_free) {
  constexpr int kThreads = 8;
  constexpr int kIters = 40000;
  std::vector<std::thread> ts;
  for (int t = 0; t < kThreads; ++t) {
    ts.emplace_back([t] {
      struct Slot {
        unsigned char* p = nullptr;
        std::size_t n = 0;
        unsigned char tag = 0;
      } ring[64];
      std::mt19937 rng(t + 1);
      for (int i = 0; i < kIters; ++i) {
        Slot& s = ring[i & 63];
        if (s.p) {
          FF_CHECK(pattern_ok(s.p, s.n, s.tag));
          ff_free(s.p);
        }
        s.n = 1 + rng() % 1500;
        s.tag = static_cast<unsigned char>(rng());
        s.p = static_cast<unsigned char*>(ff_malloc(s.n));
        FF_CHECK(s.p != nullptr);
        std::memset(s.p, s.tag, s.n);
      }
      for (Slot& s : ring)
        if (s.p) ff_free(s.p);
    });
  }
  for (auto& th : ts) th.join();
}

FF_TEST(cross_thread_free_producer_consumer) {
  struct Item {
    unsigned char* p;
    std::size_t n;
    unsigned char tag;
  };
  constexpr int kProducers = 2, kConsumers = 2, kPerProducer = 30000;
  std::mutex mu;
  std::condition_variable cv;
  std::deque<Item> q;
  int producers_done = 0;
  std::atomic<int> freed{0};

  std::vector<std::thread> ts;
  for (int t = 0; t < kProducers; ++t)
    ts.emplace_back([&, t] {
      std::mt19937 rng(100 + t);
      for (int i = 0; i < kPerProducer; ++i) {
        Item it;
        it.n = 1 + rng() % 800;
        it.tag = static_cast<unsigned char>(rng());
        it.p = static_cast<unsigned char*>(ff_malloc(it.n));
        FF_CHECK(it.p != nullptr);
        std::memset(it.p, it.tag, it.n);
        {
          std::lock_guard<std::mutex> lk(mu);
          q.push_back(it);
        }
        cv.notify_one();
      }
      {
        std::lock_guard<std::mutex> lk(mu);
        ++producers_done;
      }
      cv.notify_all();
    });
  for (int t = 0; t < kConsumers; ++t)
    ts.emplace_back([&] {
      for (;;) {
        Item it;
        {
          std::unique_lock<std::mutex> lk(mu);
          cv.wait(lk, [&] { return !q.empty() || producers_done == kProducers; });
          if (q.empty()) return;
          it = q.front();
          q.pop_front();
        }
        FF_CHECK(pattern_ok(it.p, it.n, it.tag));
        ff_free(it.p);  // freed on a different thread than the one that allocated it
        freed.fetch_add(1);
      }
    });
  for (auto& th : ts) th.join();
  FF_CHECK(freed.load() == kProducers * kPerProducer);
}

FF_TEST(thread_churn_and_exit_flush) {
  for (int round = 0; round < 20; ++round) {
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t)
      ts.emplace_back([t] {
        std::vector<void*> v;
        for (int i = 0; i < 300; ++i) v.push_back(ff_malloc(8 + (i * 37 + t) % 1800));
        for (void* p : v) {
          FF_CHECK(p != nullptr);
          ff_free(p);
        }
      });
    for (auto& th : ts) th.join();
  }
  // Blocks flushed by exited threads must be reusable here.
  std::vector<void*> v;
  for (int i = 0; i < 1000; ++i) {
    void* p = ff_malloc(8 + (i * 37) % 1800);
    FF_CHECK(p != nullptr);
    std::memset(p, 1, 8);
    v.push_back(p);
  }
  for (void* p : v) ff_free(p);
}

FF_TEST(free_after_allocating_thread_exited) {
  std::vector<void*> v;
  std::thread([&] {
    for (int i = 0; i < 200; ++i) {
      void* p = ff_malloc(200);
      std::memset(p, 0x33, 200);
      v.push_back(p);
    }
  }).join();
  for (void* p : v) ff_free(p);
}
