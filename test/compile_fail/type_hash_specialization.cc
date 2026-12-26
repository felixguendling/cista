// EXPECT: overload_type_hash_instead_of_specializing_it
// An explicit specialization would not be called: it must not compile.
#include "cista/type_hash/type_hash.h"
struct s {
  int a;
};
template <>
cista::hash_t cista::type_hash<s>(s const&, cista::hash_t const h,
                                  std::map<cista::hash_t, unsigned>&) noexcept {
  return cista::hash_combine(h, 1234);
}
int main() { return static_cast<int>(cista::type_hash<s>()); }
