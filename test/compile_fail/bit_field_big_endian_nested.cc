// EXPECT: bit-fields cannot be serialized with
// A nested type with bit-fields, all of whose members are single bytes.
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] flags {
  unsigned char a : 3;
  unsigned char b : 5;
};
struct s {
  char x;
  flags f;
};
int main() {
  s v{};
  auto b = cista::serialize<cista::mode::SERIALIZE_BIG_ENDIAN>(v);
  (void)b;
}
