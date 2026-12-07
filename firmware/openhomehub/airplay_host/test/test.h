// Minimal test harness (no dependencies): TEST(name) { CHECK(...); } and TEST_MAIN() once per binary.
#pragma once
#include <stdio.h>
#include <string>
#include <vector>
#include <sstream>

namespace t {
struct Case { const char* name; void (*fn)(); };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }
struct Reg { Reg(const char* n, void (*f)()) { cases().push_back({n, f}); } };
template <class A> std::string show(const A& a) { std::ostringstream o; o << a; return o.str(); }
inline std::string show(const unsigned char& a) { return std::to_string((int)a); }
inline std::string show(const signed char& a) { return std::to_string((int)a); }
}  // namespace t

#define TEST(name) static void test_##name(); static t::Reg reg_##name(#name, test_##name); static void test_##name()
#define CHECK(cond) do { if (!(cond)) { printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); t::failures()++; } } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (!(_a == _b)) { \
  printf("    FAIL %s:%d: %s == %s\n      got  %s\n      want %s\n", __FILE__, __LINE__, #a, #b, t::show(_a).c_str(), t::show(_b).c_str()); \
  t::failures()++; } } while (0)

#define TEST_MAIN() \
  int main() { \
    ap::crypto_init(); \
    int failedCases = 0; \
    for (auto& c : t::cases()) { int before = t::failures(); printf("  %s\n", c.name); c.fn(); \
      if (t::failures() != before) failedCases++; } \
    printf("%zu tests, %zu passed, %d failed\n", t::cases().size(), t::cases().size() - failedCases, failedCases); \
    return failedCases ? 1 : 0; }
