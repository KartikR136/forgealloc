#pragma once
// ForgeAlloc public API.
#include <cstddef>

#ifndef FORGEALLOC_DEBUG
#define FORGEALLOC_DEBUG 0
#endif

namespace forgealloc {

// malloc/free replacements. Returned pointers are 16-byte aligned.
// ff_malloc returns nullptr when memory cannot be obtained. ff_free(nullptr) is a no-op.
void* ff_malloc(std::size_t size) noexcept;
void ff_free(void* ptr) noexcept;

// ---- Debug facilities (active only in the forgealloc_debug library) ----
enum class ErrorKind { DoubleFree, InvalidFree };
using ErrorHandler = void (*)(ErrorKind kind, void* ptr);

// Install a custom handler (nullptr restores the default: print + abort).
// If a handler returns, the offending free() is ignored. Returns the previous handler.
ErrorHandler ff_set_error_handler(ErrorHandler handler) noexcept;

std::size_t ff_debug_live_allocations() noexcept;  // blocks currently allocated
std::size_t ff_debug_live_bytes() noexcept;        // requested bytes currently allocated
std::size_t ff_debug_report_leaks() noexcept;      // prints leaks to stderr, returns count
                                                   // (also runs automatically at exit)

inline constexpr bool kDebugChecks = FORGEALLOC_DEBUG != 0;

}  // namespace forgealloc
