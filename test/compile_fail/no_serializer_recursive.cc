// EXPECT: cista: app::node::value[]<1> (type app::foo) has no serializer
// A recursive type: the search terminates and does not go around the cycle.
#include "cista/serialization.h"
namespace data = cista::offset;
namespace app {
struct foo {
  explicit foo(int);
  int a;
};
struct node {
  data::vector<node> children;
  data::unique_ptr<node> next;
  cista::variant<int, foo> value[2];
};
}  // namespace app
void go(app::node& v) { cista::serialize(v); }
