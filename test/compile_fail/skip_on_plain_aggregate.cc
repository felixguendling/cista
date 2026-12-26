// EXPECT: skip is only allowed in types marked
#include "cista/serialization.h"
struct s {
  int a;
  [[= cista::attr::skip]] int b;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
