// EXPECT: cista: secret (type secret) cannot be loaded
// DEEP_CHECK has to check the target of the pointer.
#include "cista/serialization.h"
class secret {
  cista::offset::string s_;
};
struct root {
  cista::offset::ptr<secret> p_;
};
void go(cista::byte_buf& b) {
  cista::deserialize<root, cista::mode::DEEP_CHECK>(b);
}
