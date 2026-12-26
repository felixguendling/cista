// EXPECT: app::graph::edges[]::second[]::f (type app::foo) has no serializer
// An element of a container. foo has a virtual function, so edge does not have
// standard layout: the message still names foo.
#include "cista/serialization.h"
namespace data = cista::offset;
namespace app {
struct foo {
  virtual ~foo();
  int a;
};
struct edge {
  int x;
  foo f;
};
struct graph {
  data::vector<cista::pair<int, data::unique_ptr<edge>>> edges;
};
}  // namespace app
void go(app::graph& v) { cista::serialize(v); }
