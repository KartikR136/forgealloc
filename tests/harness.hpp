#pragma once
// Tiny zero-dependency test harness.
#include <atomic>
#include <cstdio>
#include <vector>

namespace fftest {

struct Case {
  const char* name;
  void (*fn)();
};
inline std::vector<Case>& cases() {
  static std::vector<Case> c;
  return c;
}
inline std::atomic<int>& failures() {
  static std::atomic<int> f{0};
  return f;
}
struct Registrar {
  Registrar(const char* n, void (*f)()) { cases().push_back({n, f}); }
};

}  // namespace fftest

#define FF_TEST(name)                                     \
  static void name();                                     \
  static fftest::Registrar ff_reg_##name(#name, &name);   \
  static void name()

// Safe to call from worker threads.
#define FF_CHECK(cond)                                                              \
  do {                                                                              \
    if (!(cond)) {                                                                  \
      std::fprintf(stderr, "    CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      fftest::failures().fetch_add(1);                                              \
    }                                                                               \
  } while (0)
