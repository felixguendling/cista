// EXPECT: T has cista_members(), which decides the order of the members at run
// time The declaration order is not the order of cista_members().
#include "cista/reflection/member_index.h"
struct s {
  auto cista_members() { return std::tie(b_, a_); }
  int a_, b_;
};
int main() { return static_cast<int>(cista::member_index<&s::a_>()); }
