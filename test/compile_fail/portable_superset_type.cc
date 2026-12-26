// EXPECT: CISTA_PORTABLE: the C++17 backend cannot read this type
// A superset type (here: an empty base) is rejected with CISTA_PORTABLE, for
// code that must also build as C++17.
#define CISTA_PORTABLE
#include "cista/serialization.h"
struct empty {};
struct s : empty {
  int a;
  int b;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
