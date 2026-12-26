// EXPECT: has data members in more than one class of its hierarchy
// Only the members of one class would be compared.
#include "cista/reflection/comparable.h"
struct base {
  int a;
};
struct s : base {
  CISTA_COMPARABLE()
  int b;
};
int main() { return s{{1}, 2} == s{{2}, 2} ? 0 : 1; }
