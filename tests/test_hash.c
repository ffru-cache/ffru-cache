/*
 * The hash functions must keep producing the values of the reference
 * MurmurHash code the original implementation used: item placement, and with
 * it every golden digest, depends on them.  Vectors assume a little-endian
 * machine.
 */
#include <stdint.h>

#include "../src/ffru_hash.h"
#include "support/test.h"

static const struct {
  int len;
  uint64_t seed;
  uint64_t murmur64a;
  uint64_t murmur32;
} vectors[] = {
  {1, 0x12d687ULL, 0x7832378d6336f222ULL, 0x729a17f5ULL},
  {3, 0x12d687ULL, 0xa8c5cc6e2c5c9987ULL, 0x12d41605ULL},
  {4, 0x12d687ULL, 0xc26bc5e29b85adc0ULL, 0x8fe11d1bULL},
  {7, 0x12d687ULL, 0x48ab8032cf48a9e4ULL, 0x67b2b995ULL},
  {8, 0x12d687ULL, 0x97bc0d6fdf4f5548ULL, 0x9ddbc8dfULL},
  {9, 0x12d687ULL, 0xe0b64913ea4526f0ULL, 0x6cecd034ULL},
  {12, 0x12d687ULL, 0xb5a2b99b1171d521ULL, 0x739eb8a1ULL},
  {16, 0x12d687ULL, 0x95ad7421abdc9e40ULL, 0x538d2bb7ULL},
  {23, 0x12d687ULL, 0xf97bbec8b466b8d9ULL, 0x40a55b02ULL},
  {1, 0x12d688ULL, 0x227aa4907cff1848ULL, 0x796abb6bULL},
  {3, 0x12d688ULL, 0x80e2c4a774eda9f7ULL, 0x673dfb1bULL},
  {4, 0x12d688ULL, 0x8e8d1a574aa35757ULL, 0x8a88c35dULL},
  {7, 0x12d688ULL, 0xfefb2ad80dbd35f3ULL, 0xbeb1ed02ULL},
  {8, 0x12d688ULL, 0xb51abed79d76f23fULL, 0xc4efd816ULL},
  {9, 0x12d688ULL, 0xaf3e18048b43276fULL, 0x79d23c3aULL},
  {12, 0x12d688ULL, 0x01ab46aca4c13c74ULL, 0xf317aa5eULL},
  {16, 0x12d688ULL, 0x8f1f33461504caacULL, 0x41def2e1ULL},
  {23, 0x12d688ULL, 0xb28c69801b92a12eULL, 0x84b9938aULL},
  {1, 0x0ULL, 0x0d5d347e79e917eaULL, 0xb472a3f5ULL},
  {3, 0x0ULL, 0xeb79fa711a44bb47ULL, 0x47ecb7e5ULL},
  {4, 0x0ULL, 0x866263788ab3e2f7ULL, 0x05d5bcfeULL},
  {7, 0x0ULL, 0x83d6d69c8462799cULL, 0xbc435931ULL},
  {8, 0x0ULL, 0x30d784eb06d314dfULL, 0x23779f10ULL},
  {9, 0x0ULL, 0x5c59b94e255faddaULL, 0x0b8d9bb4ULL},
  {12, 0x0ULL, 0x524b47e3110038a4ULL, 0x10ce8463ULL},
  {16, 0x0ULL, 0x9f365ec0adfe3bc9ULL, 0xc141eac0ULL},
  {23, 0x0ULL, 0x8122a1021eea8273ULL, 0xb2deaaa7ULL},
  {1, 0xffffffffffULL, 0xd185576c01b753f4ULL, 0x1b110e44ULL},
  {3, 0xffffffffffULL, 0x5dae4adc751a7bc2ULL, 0x44b012f0ULL},
  {4, 0xffffffffffULL, 0x23bcd2e74652ab85ULL, 0x480efe60ULL},
  {7, 0xffffffffffULL, 0x4bd380d1acc8b170ULL, 0x57bd514dULL},
  {8, 0xffffffffffULL, 0xdab71242ab834070ULL, 0xf71af043ULL},
  {9, 0xffffffffffULL, 0xa52b70b68baff5d3ULL, 0x52814d3cULL},
  {12, 0xffffffffffULL, 0x27a43ac1500afac7ULL, 0x3e15640bULL},
  {16, 0xffffffffffULL, 0x55b371b0ed9b595eULL, 0xa592f53eULL},
  {23, 0xffffffffffULL, 0x3dc227c1085ee358ULL, 0x47297764ULL},
};

static int little_endian(void) {
  const uint16_t one = 1;
  return *(const unsigned char *)&one == 1;
}

int main(void) {
  unsigned char buf[33];
  /* Offset by one byte so that the functions are exercised on unaligned keys. */
  unsigned char *key = buf + 1;
  for (int i = 0; i < 32; i++) key[i] = (unsigned char)(i * 37 + 11);

  if (!little_endian()) {
    printf("test_hash          skipped (vectors are little-endian)\n");
    return 0;
  }
  for (size_t i = 0; i < sizeof vectors / sizeof vectors[0]; i++) {
    CHECK_MSG(ffru_murmurhash64a(key, vectors[i].len, vectors[i].seed) == vectors[i].murmur64a,
              "murmurhash64a, len %d", vectors[i].len);
    CHECK_MSG(ffru_murmurhash32(key, vectors[i].len, vectors[i].seed) == vectors[i].murmur32,
              "murmurhash32, len %d", vectors[i].len);
  }
  TEST_SUMMARY("test_hash");
}
