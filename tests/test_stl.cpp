#include <functional>
#include <list>
#include <map>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "forgealloc/allocator.hpp"
#include "forgealloc/stl_allocator.hpp"
#include "harness.hpp"

using namespace forgealloc;

using FString = std::basic_string<char, std::char_traits<char>, ForgeAllocator<char>>;

FF_TEST(stl_containers_work_and_do_not_leak) {
  const std::size_t before = ff_debug_live_allocations();
  {
    std::vector<int, ForgeAllocator<int>> v;
    long long sum = 0;
    for (int i = 0; i < 100000; ++i) v.push_back(i);
    for (int x : v) sum += x;
    FF_CHECK(sum == 4999950000LL);

    std::list<int, ForgeAllocator<int>> l;
    for (int i = 0; i < 5000; ++i) l.push_back(i);
    FF_CHECK(l.size() == 5000 && l.back() == 4999);

    std::map<int, FString, std::less<int>, ForgeAllocator<std::pair<const int, FString>>> m;
    for (int i = 0; i < 2000; ++i) m[i] = FString(40, static_cast<char>('a' + i % 26));
    FF_CHECK(m.size() == 2000 && m[25][0] == 'z' && m[25].size() == 40);

    std::unordered_map<int, int, std::hash<int>, std::equal_to<int>,
                       ForgeAllocator<std::pair<const int, int>>>
        um;
    for (int i = 0; i < 20000; ++i) um[i] = i * 2;
    FF_CHECK(um.size() == 20000 && um[777] == 1554);
  }
  if (kDebugChecks) FF_CHECK(ff_debug_live_allocations() == before);
}

FF_TEST(stl_allocator_equality_and_rebind) {
  ForgeAllocator<int> a;
  ForgeAllocator<double> b;
  FF_CHECK(a == b);
  FF_CHECK(!(a != b));
}

FF_TEST(stl_containers_multithreaded) {
  std::vector<std::thread> ts;
  for (int t = 0; t < 4; ++t)
    ts.emplace_back([t] {
      std::vector<FString, ForgeAllocator<FString>> v;
      for (int i = 0; i < 5000; ++i) v.emplace_back(FString(40, static_cast<char>('A' + (i + t) % 26)));
      for (int i = 0; i < 5000; ++i) FF_CHECK(v[i].size() == 40 && v[i][0] == 'A' + (i + t) % 26);
    });
  for (auto& th : ts) th.join();
}
