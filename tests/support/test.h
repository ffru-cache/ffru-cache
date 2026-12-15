/* A very small test harness: CHECK records failures, TEST_SUMMARY reports. */
#ifndef FFRU_TEST_TEST_H
#define FFRU_TEST_TEST_H

#include <stdio.h>

static int test_checks = 0;
static int test_failures = 0;

#define CHECK(cond)                                                          \
  do {                                                                       \
    test_checks++;                                                           \
    if (!(cond)) {                                                           \
      test_failures++;                                                       \
      if (test_failures <= 20)                                               \
        fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
    }                                                                        \
  } while (0)

#define CHECK_MSG(cond, ...)                                                 \
  do {                                                                       \
    test_checks++;                                                           \
    if (!(cond)) {                                                           \
      test_failures++;                                                       \
      if (test_failures <= 20) {                                             \
        fprintf(stderr, "%s:%d: check failed: %s: ", __FILE__, __LINE__, #cond); \
        fprintf(stderr, __VA_ARGS__);                                        \
        fprintf(stderr, "\n");                                               \
      }                                                                      \
    }                                                                        \
  } while (0)

#define TEST_SUMMARY(name)                                                   \
  do {                                                                       \
    printf("%-18s %d checks, %d failures\n", name, test_checks, test_failures); \
    return test_failures == 0 ? 0 : 1;                                       \
  } while (0)

#endif /* FFRU_TEST_TEST_H */
