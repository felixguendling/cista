#include <complex>
#include <cstdint>
#include <array>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/hash_set.h"
#include "cista/serialization.h"
#endif

namespace complex_test {

struct signal_frame {
  std::int64_t id;
  std::complex<double> dc;
  std::array<std::complex<double>, 3> bins;
  cista::offset::vector<std::complex<float>> samples;
};

}  // namespace complex_test

TEST_CASE("std::complex type_hash and static_type_hash") {
  constexpr auto static_double =
      cista::static_type_hash<std::complex<double>>();
  constexpr auto static_float = cista::static_type_hash<std::complex<float>>();
  constexpr auto static_arr =
      cista::static_type_hash<std::array<std::complex<double>, 4>>();
  constexpr auto static_arr_other =
      cista::static_type_hash<std::array<std::complex<double>, 5>>();

  CHECK(static_double != static_float);
  CHECK(static_double != cista::static_type_hash<double>());
  CHECK(static_arr != static_arr_other);

  CHECK(cista::type_hash<std::complex<double>>() !=
        cista::type_hash<std::complex<float>>());
  CHECK(cista::type_hash<std::complex<double>>() != cista::type_hash<double>());
  CHECK(cista::type_hash<std::array<std::complex<double>, 4>>() !=
        cista::type_hash<std::array<std::complex<double>, 5>>());
}

TEST_CASE("std::complex direct and array serialization") {
  auto const run_for_mode = [](auto mode_tag) {
    constexpr auto MODE = decltype(mode_tag)::value;

    // Issue #177 exact scenario: std::array<std::complex<double>, N>
    std::array<std::complex<double>, 4> orig{
        std::complex<double>{1.5, -2.25},
        std::complex<double>{0.0, 3.75},
        std::complex<double>{-42.125, 0.0},
        std::complex<double>{3.141592653589793, -2.718281828459045},
    };

    auto buf = cista::serialize<MODE>(orig);
    auto const* deserialized =
        cista::deserialize<std::array<std::complex<double>, 4>, MODE>(buf);
    CHECK(*deserialized == orig);

    // Struct containing std::complex, std::array<std::complex>, and vector
    complex_test::signal_frame frame{
        42,
        std::complex<double>{1.0, -0.5},
        {std::complex<double>{2.0, 3.0}, std::complex<double>{-4.0, 5.0},
         std::complex<double>{6.5, -7.5}},
        cista::offset::vector<std::complex<float>>{
            std::complex<float>{0.25F, -0.75F},
            std::complex<float>{10.5F, 20.25F}},
    };

    auto frame_buf = cista::serialize<MODE>(frame);
    auto const* deserialized_frame =
        cista::deserialize<complex_test::signal_frame, MODE>(frame_buf);
    CHECK(deserialized_frame->id == frame.id);
    CHECK(deserialized_frame->dc == frame.dc);
    CHECK(deserialized_frame->bins == frame.bins);
    CHECK(deserialized_frame->samples == frame.samples);
  };

  run_for_mode(std::integral_constant<cista::mode, cista::mode::NONE>{});
  run_for_mode(
      std::integral_constant<cista::mode, cista::mode::WITH_STATIC_VERSION |
                                              cista::mode::WITH_INTEGRITY |
                                              cista::mode::ZERO_PADDING>{});
  run_for_mode(
      std::integral_constant<cista::mode, cista::mode::WITH_STATIC_VERSION |
                                              cista::mode::WITH_INTEGRITY>{});
  run_for_mode(std::integral_constant<cista::mode, cista::mode::CAST>{});
  run_for_mode(
      std::integral_constant<cista::mode, cista::mode::SERIALIZE_BIG_ENDIAN |
                                              cista::mode::WITH_STATIC_VERSION |
                                              cista::mode::WITH_INTEGRITY>{});
}

TEST_CASE("std::complex hashing and hash_set") {
  constexpr auto MODE =
      cista::mode::WITH_STATIC_VERSION | cista::mode::WITH_INTEGRITY;

  cista::offset::hash_set<std::complex<double>> set;
  set.emplace(1.0, 2.0);
  set.emplace(-3.5, 4.5);

  auto buf = cista::serialize<MODE>(set);
  auto const* deserialized =
      cista::deserialize<cista::offset::hash_set<std::complex<double>>, MODE>(
          buf);
  CHECK(deserialized->size() == 2U);
  CHECK(deserialized->find(std::complex<double>{1.0, 2.0}) !=
        deserialized->end());
  CHECK(deserialized->find(std::complex<double>{-3.5, 4.5}) !=
        deserialized->end());
  CHECK(deserialized->find(std::complex<double>{0.0, 0.0}) ==
        deserialized->end());
}
