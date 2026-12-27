// EXPECT: cista: app::holder (type app::holder) cannot be loaded
// Reflection reads the member, but not the struct that holds it: it does not
// have standard layout.
#include "cista/serialization.h"
namespace app {
struct base {
  int x_;
};
struct[[= cista::attr::reflect]] two : base {
  cista::offset::string s_;
};
struct holder {
  int a_;
  two t_;
};
}  // namespace app
void go(cista::byte_buf& b) { cista::deserialize<app::holder>(b); }
