#include <cstdint>
#include <cstring>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/hash_map.h"
#include "cista/containers/vector.h"
#include "cista/serialization.h"
#endif

namespace data = cista::offset;

namespace endian_test {

enum class color : std::uint16_t { RED = 0x1234 };

using meters = cista::strong<double, struct meters_>;

struct values {
  float f_{0.0F};
  color c_{color::RED};
  double d_{0.0};
  meters s_{0.0};
  data::vector<float> v_;
  data::hash_map<std::uint32_t, double> m_;
};

// Does the file contain the bytes of val at pos, most significant byte first?
template <typename T, typename Bits>
bool is_big_endian(cista::byte_buf const& buf, std::ptrdiff_t const pos,
                   T const val, Bits bits) {
  std::memcpy(&bits, &val, sizeof(val));
  for (auto i = 0U; i != sizeof(val); ++i) {
    auto const expected =
        static_cast<std::uint8_t>(bits >> (8U * (sizeof(val) - 1U - i)));
    if (buf[static_cast<std::size_t>(pos) + i] != expected) {
      return false;
    }
  }
  return true;
}

}  // namespace endian_test

TEST_CASE("floating point numbers and enums in big endian files") {
  using namespace endian_test;
  constexpr auto const kMode =
      cista::mode::SERIALIZE_BIG_ENDIAN | cista::mode::DEEP_CHECK;

  // An ordinary, very small number. With swapped bytes, it is a signaling NaN.
  // 32bit x86 changes its bits if it is handled as float in this state.
  auto small = 0.0F;
  auto const small_bits = std::uint32_t{0x0100807FU};
  std::memcpy(&small, &small_bits, sizeof(small));

  auto in = values{};
  in.f_ = 1.5F;
  in.d_ = -2.25;
  in.s_ = meters{42.5};
  in.v_.emplace_back(small);
  in.v_.emplace_back(3.5F);
  in.m_.emplace(7U, 0.25);
  auto buf = cista::serialize<kMode>(in);

  // All values are written in big endian on every machine.
  CHECK(is_big_endian(buf, cista_member_offset(values, f_), 1.5F,
                      std::uint32_t{}));
  CHECK(is_big_endian(buf, cista_member_offset(values, c_), color::RED,
                      std::uint16_t{}));
  CHECK(is_big_endian(buf, cista_member_offset(values, d_), -2.25,
                      std::uint64_t{}));
  CHECK(is_big_endian(buf, cista_member_offset(values, s_), 42.5,
                      std::uint64_t{}));

  // Loading gives back the same values, down to the last bit for the small
  // number.
  auto const& out = *cista::deserialize<values, kMode>(buf);
  CHECK(std::memcmp(&out.f_, &in.f_, sizeof(in.f_)) == 0);
  CHECK(out.c_ == color::RED);
  CHECK(std::memcmp(&out.d_, &in.d_, sizeof(in.d_)) == 0);
  CHECK(std::memcmp(&out.s_, &in.s_, sizeof(in.s_)) == 0);
  REQUIRE(out.v_.size() == 2U);
  CHECK(std::memcmp(&out.v_[0], &small_bits, sizeof(small_bits)) == 0);
  CHECK(std::memcmp(&out.v_[1], &in.v_[1], sizeof(in.v_[1])) == 0);
  CHECK(std::memcmp(&out.m_.at(7U), &in.m_.at(7U), sizeof(double)) == 0);
}
