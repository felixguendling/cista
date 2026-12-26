// EXPECT: bit-fields are only supported in types marked
#include "cista/serialization.h"
struct s {
  int a : 3;
  int b;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
