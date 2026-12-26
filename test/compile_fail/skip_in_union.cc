// EXPECT: a union is copied as it is
// Nobody knows which member of the union is alive: its skipped members cannot
// be written as 0.
#include "cista/serialization.h"
struct[[= cista::attr::reflect]] record {
  int id_;
  [[= cista::attr::skip]] int secret_;
};
union either {
  record r_;
  int i_;
};
struct holder {
  either e_;
};
void go(holder& h) { cista::serialize(h); }
