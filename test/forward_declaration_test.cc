// User code may declare Cista's generic functions itself, before or after it
// includes the serialization, and specialize them.

#include "doctest.h"

#include <cstdint>
#include <utility>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/engine/overload_tags.h"
#include "cista/offset_t.h"
#endif

namespace cista {

// cista::detail::generic_tag<T> is the return type in every build.
template <typename Ctx, typename T>
detail::generic_tag<T> serialize(Ctx&, T const*, offset_t const);
template <typename Ctx, typename T>
detail::generic_tag<T> convert_endian_and_ptr(Ctx const&, T*);
template <typename Ctx, typename T>
detail::generic_tag<T> check_state(Ctx const&, T*);
template <typename Ctx, typename T, typename Fn>
detail::generic_tag<T> recurse(Ctx&, T*, Fn&&);
template <typename Ctx, typename T>
detail::generic_tag<T> deserialize(Ctx const&, T*);

#if !CISTA_HAS_REFLECTION
// It is void unless the build uses reflection: code written for older versions
// says `void` and declares the same functions. (Two different functions would
// make every call below ambiguous.)
template <typename Ctx, typename T>
void serialize(Ctx&, T const*, offset_t const);
template <typename Ctx, typename T>
void convert_endian_and_ptr(Ctx const&, T*);
template <typename Ctx, typename T>
void check_state(Ctx const&, T*);
template <typename Ctx, typename T, typename Fn>
void recurse(Ctx&, T*, Fn&&);
template <typename Ctx, typename T>
void deserialize(Ctx const&, T*);
#endif

}  // namespace cista

#ifndef SINGLE_HEADER
#include "cista/serialization.h"
#endif

namespace data = cista::offset;

namespace forward_declaration {

struct inner {
  std::int32_t a_;
  data::string b_;
};

struct outer {
  data::vector<inner> v_;
  data::unique_ptr<inner> p_;
};

struct specialized {
  std::int32_t a_;
};

}  // namespace forward_declaration

TEST_CASE("generic functions can be forward-declared") {
  using namespace forward_declaration;
  constexpr auto const MODE =
      cista::mode::WITH_VERSION | cista::mode::DEEP_CHECK;
  auto o = outer{};
  o.v_.emplace_back(inner{1, data::string{"some string on the heap, please"}});
  o.p_ = data::make_unique<inner>(inner{2, data::string{"short"}});
  auto const buf = cista::serialize<MODE>(o);
  auto const* l = cista::deserialize<outer, MODE>(buf);
  REQUIRE(l->v_.size() == 1U);
  CHECK(l->v_[0].a_ == 1);
  CHECK(l->v_[0].b_ == o.v_[0].b_);
  CHECK(l->p_->a_ == 2);
}

#if !CISTA_HAS_REFLECTION

namespace cista {

using specialized_ctx = serialization_context<buf<byte_buf>, mode::NONE>;

template <>
void serialize<specialized_ctx, forward_declaration::specialized>(
    specialized_ctx& c, forward_declaration::specialized const* el,
    offset_t const pos) {
  c.write(pos, el->a_ + 1000);
}

}  // namespace cista

TEST_CASE("the generic serialize can be specialized") {
  using forward_declaration::specialized;
  auto v = data::vector<specialized>{};
  v.push_back(specialized{1});
  auto const buf = cista::serialize(v);
  CHECK((*cista::deserialize<data::vector<specialized>>(buf))[0].a_ == 1001);
}

#endif
