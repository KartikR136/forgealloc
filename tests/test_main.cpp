#include <cstdio>
#include <cstring>

#include "harness.hpp"

int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int ran = 0, failed = 0;
  for (const auto& c : fftest::cases()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    const int before = fftest::failures().load();
    std::printf("[ RUN  ] %s\n", c.name);
    std::fflush(stdout);
    c.fn();
    const bool ok = fftest::failures().load() == before;
    std::printf("[ %s ] %s\n", ok ? " OK " : "FAIL", c.name);
    ++ran;
    if (!ok) ++failed;
  }
  std::printf("\n%d test(s) run, %d failed\n", ran, failed);
  return failed ? 1 : 0;
}
