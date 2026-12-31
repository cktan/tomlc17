#include "../../src/tomlc17.c"
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

static void failed() {
  printf("FAILED\n");
  exit(1);
}

#define CHECK(x)                                                               \
  if (x)                                                                       \
    ;                                                                          \
  else                                                                         \
    failed()

static bool equiv(const char *doc1, const char *doc2) {
  toml_result_t r1 = toml_parse(doc1, strlen(doc1));
  toml_result_t r2 = toml_parse(doc2, strlen(doc2));
  CHECK(r1.ok);
  CHECK(r2.ok);
  bool eq = toml_equiv(&r1, &r2);
  toml_free(r1);
  toml_free(r2);
  return eq;
}

// Tables are unordered maps: same keys in a different order are equivalent.
static void test_key_reorder() {
  printf("Running test_key_reorder...\n");
  CHECK(equiv("a = 1\nb = 2\n", "b = 2\na = 1\n"));
}

static void test_nested_reorder() {
  printf("Running test_nested_reorder...\n");
  const char *doc1 = "[t]\n"
                     "x = 1\n"
                     "y = 2\n";
  const char *doc2 = "[t]\n"
                     "y = 2\n"
                     "x = 1\n";
  CHECK(equiv(doc1, doc2));
}

// Keyvals and subtables may appear in any relative order.
static void test_keyval_and_subtable_reorder() {
  printf("Running test_keyval_and_subtable_reorder...\n");
  const char *doc1 = "[t]\n"
                     "a = 1\n"
                     "[t.sub]\n"
                     "b = 2\n";
  const char *doc2 = "[t.sub]\n"
                     "b = 2\n"
                     "[t]\n"
                     "a = 1\n";
  CHECK(equiv(doc1, doc2));
}

static void test_different_value() {
  printf("Running test_different_value...\n");
  CHECK(!equiv("a = 1\nb = 2\n", "a = 1\nb = 3\n"));
}

static void test_missing_key() {
  printf("Running test_missing_key...\n");
  CHECK(!equiv("a = 1\nb = 2\n", "a = 1\n"));
}

// Same size, different key names.
static void test_different_key() {
  printf("Running test_different_key...\n");
  CHECK(!equiv("a = 1\nb = 2\n", "a = 1\nc = 2\n"));
}

// Arrays stay order-sensitive.
static void test_array_order_matters() {
  printf("Running test_array_order_matters...\n");
  CHECK(equiv("x = [1, 2, 3]\n", "x = [1, 2, 3]\n"));
  CHECK(!equiv("x = [1, 2, 3]\n", "x = [3, 2, 1]\n"));
}

// Use explicit encodings so the test data is not rounded or flushed to zero.
static void test_float_values() {
  printf("Running test_float_values...\n");
  static const struct {
    uint64_t a, b;
    bool expected;
  } cases[] = {
      {0x0000000000000001ULL, 0x0000000000000000ULL, false}, // subnormal/zero
      {0x00000000000007e8ULL, 0x0000000000000000ULL, false},
      {0x0000000000000001ULL, 0x0000000000000002ULL, false},
      {0x8000000000000001ULL, 0x8000000000000000ULL, false},
      {0x0000000000000001ULL, 0x8000000000000001ULL, false},
      {0x0000000000000001ULL, 0x0000000000000001ULL, true},
      {0x8000000000000001ULL, 0x8000000000000001ULL, true},
      {0x000fffffffffffffULL, 0x0010000000000000ULL, false}, // normal boundary
      {0x0000000000000000ULL, 0x8000000000000000ULL, true},  // signed zeros
      {0x3ff0000000000000ULL, 0x3ff0000000000000ULL, true},  // 1.0
      {0x3ff0000000000000ULL, 0xbff0000000000000ULL, false},
      {0x7ff0000000000000ULL, 0x7ff0000000000000ULL, true}, // infinities
      {0x7ff0000000000000ULL, 0xfff0000000000000ULL, false},
      {0x7ff0000000000000ULL, 0x7fefffffffffffffULL, false},
      {0x7ff8000000000001ULL, 0x7ff8000000000002ULL, true}, // NaN payloads
      {0x7ff8000000000001ULL, 0xfff8000000000002ULL, true}, // NaN signs
      {0x7ff8000000000001ULL, 0x7ff0000000000000ULL, false},
      {0x7ff8000000000001ULL, 0x0000000000000000ULL, false},
      {0x7ff8000000000001ULL, 0x3ff0000000000000ULL, false},
  };
  toml_result_t r1 = toml_parse("x = 0.0", 7);
  toml_result_t r2 = toml_parse("x = 0.0", 7);
  CHECK(r1.ok);
  CHECK(r2.ok);
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    memcpy(&r1.toptab.u.tab.value[0].u.fp64, &cases[i].a, sizeof(double));
    memcpy(&r2.toptab.u.tab.value[0].u.fp64, &cases[i].b, sizeof(double));
    CHECK(toml_equiv(&r1, &r2) == cases[i].expected);
    CHECK(toml_equiv(&r2, &r1) == cases[i].expected);
  }
  toml_free(r1);
  toml_free(r2);
}

// A caller can enable input flushing even when the library uses normal flags.
static void test_float_input_flushing() {
#if defined(__SSE2__)
  printf("Running test_float_input_flushing (MXCSR.DAZ)...\n");
  unsigned saved = _mm_getcsr();
  _mm_setcsr(saved | (1U << 6));
  CHECK(_mm_getcsr() & (1U << 6));
  test_float_values();
  _mm_setcsr(saved);
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
  printf("Running test_float_input_flushing (FPCR.FZ)...\n");
  uint64_t saved, enabled;
  __asm__ volatile("mrs %0, fpcr" : "=r"(saved));
  enabled = saved | (1ULL << 24);
  __asm__ volatile("msr fpcr, %0\n\tisb" : : "r"(enabled) : "memory");
  __asm__ volatile("mrs %0, fpcr" : "=r"(enabled));
  CHECK(enabled & (1ULL << 24));
  test_float_values();
  __asm__ volatile("msr fpcr, %0\n\tisb" : : "r"(saved) : "memory");
#endif
}

int main() {
  test_key_reorder();
  test_nested_reorder();
  test_keyval_and_subtable_reorder();
  test_different_value();
  test_missing_key();
  test_different_key();
  test_array_order_matters();
  test_float_values();
  test_float_input_flushing();

  printf("All tests completed.\n");
  return 0;
}
