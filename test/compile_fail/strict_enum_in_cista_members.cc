// EXPECT: is neither an enum nor an array of enums
// The annotation would not be checked: it belongs on the enum type.
#include "cista/serialization.h"
enum class color : unsigned char { red, green };
struct s {
  auto cista_members() { return std::tie(c); }
  [[= cista::attr::strict_enum]] cista::offset::vector<color> c;
};
int main() {
  auto buf = cista::byte_buf(64);
  (void)cista::deserialize<s>(buf);
}
