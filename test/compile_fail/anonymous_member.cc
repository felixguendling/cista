// EXPECT: anonymous struct or union member
// A plain aggregate with an anonymous struct member is rejected.
#include "cista/serialization.h"
struct s {
  int a;
  struct {
    int b;
  } anon;  // named member of an unnamed type is fine
  struct {
    int c;
  };  // anonymous member: rejected
};
int main() {
  s v{};
  auto b = cista::serialize(v);
  (void)b;
}
