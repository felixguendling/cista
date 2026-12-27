// EXPECT: cista: app::holder::t_ (type app::secret) cannot be loaded; implement cista_members() or deserialize() for it, mark it [[=cista::attr::reflect]], or implement an empty check_state() if loading has nothing to do
// Saving it is an error, too, but a program may only load.
#include "cista/serialization.h"
namespace app {
class secret {
public:
  int x_;

private:
  cista::offset::string s_;
};
struct holder {
  int a_;
  secret t_;
};
struct root {
  cista::offset::vector<holder> v_;
};
}  // namespace app
void go(cista::byte_buf& b) { cista::deserialize<app::root>(b); }
