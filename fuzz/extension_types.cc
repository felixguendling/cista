// Fuzzes the features that only the reflection engine has: strict enums and
// flags, the schema hash and extension types, together with ZERO_PADDING. Built
// by the GCC replay only (CMake: cista-fuzz-extension_types-replay).

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "cista/serialization.h"
#include "cista/targets/file.h"

namespace data = cista::offset;

enum class[[= cista::attr::strict_enum]] color : std::uint8_t {
  red = 1,
  green = 2,
  blue = 7
};

enum class[[= cista::attr::strict_flags]] rights : std::uint16_t {
  read = 1,
  write = 2,
  execute = 8
};

enum class level : std::uint32_t { low, high };  // checked where annotated

struct[[= cista::attr::reflect]] header {
  color color_;
  std::uint32_t id_;
};

struct entry {
  color color_;
  rights rights_;
  std::uint64_t value_;
};

class[[= cista::attr::reflect]] document : public header {
public:
  template <typename Fn>
  void for_each_enum(Fn&& fn) const {
    fn(color_);
    fn(static_cast<color>(bits_));
    fn(rights_);
    fn(level_);
    for (auto const l : levels_) {
      fn(l);
    }
    for (auto const c : colors_) {
      fn(c);
    }
    for (auto const& e : entries_) {
      fn(e.color_);
      fn(e.rights_);
    }
    for (auto const& c : fixed_) {
      fn(c);
    }
    if (favorite_.has_value()) {
      fn(*favorite_);
    }
    if (choice_.index() == 1U) {
      fn(cista::get<color>(choice_));
    }
  }

  static document make() {
    auto d = document{};
    d.color_ = color::blue;
    d.id_ = 7U;
    d.bits_ = color::green;
    d.rights_ = static_cast<rights>(9U);
    d.level_ = level::high;
    d.levels_[0] = level::high;
    d.levels_[1] = level::low;
    d.cache_ = 0xFFFFU;
    d.colors_ = {color::red, color::green, color::blue};
    d.entries_.push_back(entry{color::red, rights::write, 17U});
    d.entries_.push_back(entry{color::blue, rights::read, 18U});
    d.fixed_ = {color::green, color::green};
    d.favorite_ = color::red;
    d.choice_ = color::blue;
    return d;
  }

private:
  color bits_ : 3 {color::red};
  std::uint8_t : 2;
  std::uint8_t count_ : 3 {0U};
  rights rights_{};
  [[= cista::attr::strict_enum]] level level_{};
  [[= cista::attr::strict_enum]] level levels_[2]{};
  [[= cista::attr::skip]] std::uint32_t cache_{0U};
  data::vector<color> colors_;
  data::vector<entry> entries_;
  cista::array<color, 2U> fixed_{color::red, color::red};
  cista::optional<color> favorite_;
  cista::variant<std::uint32_t, color> choice_{std::uint32_t{0U}};
};

constexpr auto const kMode =
    cista::mode::WITH_SCHEMA_HASH | cista::mode::ZERO_PADDING;

#if defined(GENERATE_SEED)
int main(int argc, char** argv) {
  if (argc != 2) {
    printf("usage: %s [seed file]\n", argv[0]);
    return 0;
  }
  auto d = document::make();
  cista::file f{argv[1], "w+"};
  cista::serialize<kMode>(f, d);
}
#else
namespace {

void require(bool const ok, char const* msg) {
  if (!ok) {
    std::fprintf(stderr, "%s\n", msg);
    std::abort();
  }
}

// Independent of the enumerator lists that the library reflects.
bool is_valid(color const c) {
  auto const x = static_cast<unsigned>(c);
  return x == 1U || x == 2U || x == 7U;
}
bool is_valid(rights const a) {
  return (static_cast<unsigned>(a) & ~0b1011U) == 0U;
}
bool is_valid(level const l) { return static_cast<unsigned>(l) <= 1U; }

// Serializes a copy of d that lives in memory filled with `fill`.
cista::byte_buf serialize_in(document const& d, unsigned char const fill) {
  alignas(document) unsigned char mem[sizeof(document)];
  std::memset(mem, fill, sizeof(mem));
  auto const copy = std::unique_ptr<document, void (*)(document*)>{
      new (mem) document(d), [](document* x) { x->~document(); }};
  return cista::serialize<kMode>(*copy);
}

template <cista::mode Mode>
void load(std::uint8_t const* data, std::size_t const size) {
  auto b = cista::buffer{reinterpret_cast<char const*>(data), size};
  auto const* d = static_cast<document const*>(nullptr);
  try {
    d = cista::deserialize<document, Mode | cista::mode::DEEP_CHECK>(b);
  } catch (std::exception const&) {
    return;  // rejected
  }

  d->for_each_enum([](auto const e) {
    require(is_valid(e), "an invalid enum value was accepted");
  });
  auto const first = serialize_in(*d, 0x00U);
  require(first == serialize_in(*d, 0xFFU),
          "ZERO_PADDING: the output depends on the padding");
  auto const* again = cista::deserialize<document, kMode>(first);
  require(serialize_in(*again, 0x55U) == first, "round trip");
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(std::uint8_t const* data,
                                      std::size_t const size) {
  // Mutations of the hash end here ...
  load<cista::mode::WITH_SCHEMA_HASH>(data, size);
  // ... and those of the content here.
  load<cista::mode::SKIP_VERSION>(data, size);
  return 0;
}
#endif
