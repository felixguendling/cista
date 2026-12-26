// EXPECT: cista: app::root::inner::f (type app::foo) has no serializer
// A direct member, one struct further down.
#include "cista/serialization.h"
namespace app {
struct foo {
  explicit foo(int);
  int a;
};
struct middle {
  int x;
  foo f;
};
struct root {
  int* pointer;  // found first by the search for pointers
  middle inner;
};
}  // namespace app
void go(app::root& v) { cista::serialize(v); }
