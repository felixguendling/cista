// EXPECT: derived inherits its members from base, which has serialization
// functions of its own The function of the user for the base class would not be
// called.
#include "cista/serialization.h"
struct base {
  int a_, b_;
};
template <typename Ctx>
void serialize(Ctx& c, base const* el, cista::offset_t const pos) {
  c.write(pos, el->a_ + 1);
}
struct derived : base {};
struct holder {
  derived d_;
};
void go(holder& h) { cista::serialize(h); }
