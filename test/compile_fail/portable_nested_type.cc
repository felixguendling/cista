// EXPECT: CISTA_PORTABLE: the C++17 backend cannot read this type
// The check also sees a type that is only an element, although such elements
// are written with one block copy.
#define CISTA_PORTABLE
#include "cista/serialization.h"
struct inner {
  int a[3];
};
struct s {
  int x;
  cista::offset::vector<inner> v;
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
