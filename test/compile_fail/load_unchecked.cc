// EXPECT: cista: secret (type secret) cannot be loaded
// Its pointers would not be converted, either.
#include "cista/serialization.h"
class secret {
  cista::raw::string s_;
};
void go(cista::byte_buf& b) { cista::unchecked_deserialize<secret>(b); }
