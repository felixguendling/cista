// EXPECT: bit-fields cannot be serialized with
// The bit order of bit-fields depends on the ABI.
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] s {
  unsigned a : 3;
  unsigned b : 5;
};
int main() {
  s v{};
  auto b = cista::serialize<cista::mode::SERIALIZE_BIG_ENDIAN>(v);
  (void)b;
}
