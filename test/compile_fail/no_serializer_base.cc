// EXPECT: cista: app::derived::foo (type app::foo) has no serializer
// A base class of an extension type.
#include "cista/serialization.h"
namespace app {
struct foo {
  explicit foo(int);
  int a;
};
struct[[= cista::attr::reflect]] derived : foo {
  int y;
};
}  // namespace app
void go(app::derived& v) { cista::serialize(v); }
