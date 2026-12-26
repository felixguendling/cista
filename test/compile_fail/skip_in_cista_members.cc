// EXPECT: which has no effect in a type with cista_members()
// The member would be written as it is.
#include "cista/serialization.h"
struct s {
  auto cista_members() { return std::tie(a); }
  int a;
  [[= cista::attr::skip]] int b;
};
struct holder {
  s x;
};
int main() {
  holder v{};
  auto b = cista::serialize(v);
  (void)b;
}
