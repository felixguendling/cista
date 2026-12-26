// EXPECT: Please implement custom type hash.
#include "cista/type_hash/type_hash.h"
class hidden {
  int a_;

public:
  int a() const { return a_; }
};
int main() { return static_cast<int>(cista::type_hash<hidden>()); }
