// EXPECT: has a user type_hash overload
#include "cista/serialization.h"
namespace n {
struct s {
  int a;
};
inline cista::hash_t type_hash(s const&, cista::hash_t h,
                               std::map<cista::hash_t, unsigned>&) {
  return h;
}
}  // namespace n
int main() { return static_cast<int>(cista::type_hash_v<n::s>); }
