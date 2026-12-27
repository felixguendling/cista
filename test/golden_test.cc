// Golden compatibility corpus: hashes and buffers never change.
//
// test/golden/hashes.txt and test/golden/buffers.bin were written by the C++17
// legacy backend before any reflection work (1d45f71, GCC 16.2). Records are
// only ever added, and always written with the headers of that release. Every
// backend must:
//   - print the same type_hash, static_type_hash and canonical_type_str,
//   - serialize the fixture values to exactly the committed bytes,
//   - deserialize the committed bytes with all checks on, and the loaded
//     value must serialize back to the same bytes.
//
// Regenerate (only when a type or value is added on purpose):
//   CISTA_GOLDEN_WRITE=1 ./cista-test -tc="golden*"
// with a C++17 build of the release the corpus is meant to pin.

#if defined(_MSC_VER)
#define _CRT_SECURE_NO_WARNINGS  // std::getenv
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#if defined(__GLIBC__) || __has_include(<malloc.h>)
#include <malloc.h>
#endif

#include "doctest.h"

#include "golden/fixture.h"

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wnrvo"
#endif

#if !defined(CISTA_GOLDEN_DIR)
#define CISTA_GOLDEN_DIR "test/golden"
#endif

namespace {

using namespace std::string_literals;
using bytes = std::vector<std::uint8_t>;

bool golden_write_mode() {
  auto const* const env = std::getenv("CISTA_GOLDEN_WRITE");
  return env != nullptr && std::string{env} == "1";
}

std::string golden_path(char const* file) {
  return std::string{CISTA_GOLDEN_DIR} + "/" + file;
}

std::string hex(std::uint64_t const v) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%016llx",
                static_cast<unsigned long long>(v));
  return buf;
}

// Makes every byte that malloc hands out deterministic (zero) while the
// fixture values are built, so that bytes which carry no data (padding,
// unused container slots) are the same in every build. glibc only.
struct deterministic_heap {
  deterministic_heap() {
#if defined(M_PERTURB)
    mallopt(M_PERTURB, 0xFF);
#endif
  }
  ~deterministic_heap() {
#if defined(M_PERTURB)
    mallopt(M_PERTURB, 0);
#endif
  }
  deterministic_heap(deterministic_heap const&) = delete;
  deterministic_heap& operator=(deterministic_heap const&) = delete;
};

constexpr bool heap_is_deterministic() {
#if defined(M_PERTURB)
  return true;
#else
  return false;
#endif
}

// cista::optional does not destroy its value. Moving the string out frees it,
// so that the test does not leak (and stays correct if optional ever does).
template <typename T>
auto release_optional(T& t, int) -> decltype(static_cast<void>(t.os)) {
  if (t.os.has_value()) {
    [[maybe_unused]] auto const s = std::move(t.os.value());
  }
}
template <typename T>
void release_optional(T&, long) {}

// A fixture value built in place in zeroed storage. fill() is found by ADL in
// golden::raw or golden::offset.
template <typename T>
struct fixture_value {
  fixture_value() {
    auto const heap = deterministic_heap{};
    std::memset(static_cast<void*>(mem_), 0, sizeof(mem_));
    t_ = new (mem_) T();
    fill(*t_);
  }
  ~fixture_value() {
    release_optional(*t_, 0);
    t_->~T();
  }
  fixture_value(fixture_value const&) = delete;
  fixture_value& operator=(fixture_value const&) = delete;

  T& get() { return *t_; }

  alignas(T) unsigned char mem_[sizeof(T)];
  T* t_;
};

// ---- registry
// ----------------------------------------------------------------

struct hash_entry {
  std::string name_;
  std::function<std::string()> line_;
  std::function<void()> check_ct_;
};

struct buffer_entry {
  std::string name_;
  std::function<bytes()> write_;
  std::function<void(bytes const&)> check_;
};

std::vector<hash_entry>& hash_entries() {
  static std::vector<hash_entry> e;
  return e;
}

std::vector<buffer_entry>& buffer_entries() {
  static std::vector<buffer_entry> e;
  return e;
}

enum flags : unsigned {
  ALL = 0U,
  NO_STATIC_HASH = 1U,
  NO_TYPE_HASH = 2U,
  NO_BIG_ENDIAN = 4U
};

#if defined(CISTA_HAS_CT_TYPE_HASH) && CISTA_HAS_CT_TYPE_HASH
template <typename T>
cista::hash_t run_time_hash() {
  return cista::detail::run_time_type_hash(cista::detail::steps_of<T>());
}
#endif

template <typename T, unsigned Flags = ALL>
void add_hash(std::string const& name) {
  hash_entries().push_back(
      hash_entry{name,
                 [name]() {
                   std::string line;
                   line += name;
                   if constexpr ((Flags & NO_TYPE_HASH) == 0U) {
                     line += ' ' + hex(cista::type_hash<T>());
                   } else {
                     line += " -";
                   }
                   if constexpr ((Flags & NO_STATIC_HASH) == 0U) {
                     line += ' ' + hex(cista::static_type_hash<T>());
                   } else {
                     line += " -";
                   }
                   line += ' ' + cista::canonical_type_str<T>();
                   return line;
                 },
                 [name]() {
  // The constant is the value that is computed at run time without it.
#if defined(CISTA_HAS_CT_TYPE_HASH) && CISTA_HAS_CT_TYPE_HASH
                   if constexpr ((Flags & NO_TYPE_HASH) == 0U) {
                     INFO(name);
                     REQUIRE(cista::has_ct_type_hash_v<T>);
                     CHECK(cista::type_hash_v<T> == run_time_hash<T>());
                   }
#endif
                 }});
}

constexpr auto const BE = cista::mode::SERIALIZE_BIG_ENDIAN;

template <typename T, bool Offset, cista::mode Mode>
void add_buffer(std::string const& name, char const* mode_name) {
  auto const full = name + '/' + mode_name;
  buffer_entries().push_back(buffer_entry{
      full,
      []() {
        auto f = fixture_value<T>{};
        return bytes{cista::serialize<Mode>(f.get())};
      },
      [full](bytes const& golden) {
        // Byte identity: this build writes exactly the committed bytes.
        if constexpr (heap_is_deterministic()) {
          auto f = fixture_value<T>{};
          auto const written = bytes{cista::serialize<Mode>(f.get())};
          INFO(full);
          CHECK(written == golden);
        }

        // The committed bytes load with every check on.
        auto copy = golden;
        T* loaded = nullptr;
        REQUIRE_NOTHROW(loaded = cista::deserialize<T, Mode>(copy));
        REQUIRE(loaded != nullptr);

        // The loaded value writes back the committed bytes.
        if constexpr (heap_is_deterministic()) {
          auto const again = bytes{cista::serialize<Mode>(*loaded)};
          INFO(full);
          CHECK(again == golden);
        }

        // Deep check accepts the committed bytes as well.
        if constexpr (!cista::is_mode_enabled(Mode, BE)) {
          auto copy2 = golden;
          CHECK_NOTHROW(
              cista::deserialize<T, Mode | cista::mode::DEEP_CHECK>(copy2));
        }
      }});
}

constexpr auto const V = cista::mode::WITH_VERSION;
constexpr auto const I = cista::mode::WITH_INTEGRITY;
constexpr auto const SV = cista::mode::WITH_STATIC_VERSION;

template <typename T, bool Offset, unsigned Flags = ALL>
void add_root(std::string const& name) {
  add_hash<T, Flags>(name);
  add_buffer<T, Offset, cista::mode::NONE>(name, "NONE");
  add_buffer<T, Offset, I>(name, "WITH_INTEGRITY");
  if constexpr ((Flags & NO_BIG_ENDIAN) == 0U) {
    add_buffer<T, Offset, BE>(name, "BIG_ENDIAN");
  }
  if constexpr ((Flags & NO_TYPE_HASH) == 0U) {
    add_buffer<T, Offset, V>(name, "WITH_VERSION");
    add_buffer<T, Offset, V | I>(name, "WITH_VERSION|WITH_INTEGRITY");
    if constexpr ((Flags & NO_BIG_ENDIAN) == 0U) {
      add_buffer<T, Offset, BE | V | I>(
          name, "BIG_ENDIAN|WITH_VERSION|WITH_INTEGRITY");
    }
  }
  if constexpr ((Flags & NO_STATIC_HASH) == 0U) {
    add_buffer<T, Offset, SV>(name, "WITH_STATIC_VERSION");
  }
}

#define GOLDEN_REGISTER(NSNAME, OFFSET)                                        \
  {                                                                            \
    namespace ns = golden::NSNAME;                                             \
    namespace data = cista::NSNAME;                                            \
    std::string const p = #NSNAME "::";                                        \
    add_root<ns::empty, OFFSET>(p + "empty");                                  \
    add_root<ns::scalars, OFFSET>(p + "scalars");                              \
    add_root<ns::floats, OFFSET>(p + "floats");                                \
    add_root<ns::enums, OFFSET>(p + "enums");                                  \
    add_root<ns::nested, OFFSET>(p + "nested");                                \
    add_root<ns::strings, OFFSET>(p + "strings");                              \
    add_root<ns::wide, OFFSET>(p + "wide");                                    \
    add_root<ns::cstrings, OFFSET, NO_TYPE_HASH | NO_STATIC_HASH>(p +          \
                                                                  "cstrings"); \
    add_root<ns::vectors, OFFSET>(p + "vectors");                              \
    add_root<ns::graph, OFFSET>(p + "graph");                                  \
    add_root<ns::indexed_graph, OFFSET>(p + "indexed_graph");                  \
    add_root<ns::maps, OFFSET>(p + "maps");                                    \
    add_root<ns::misc, OFFSET>(p + "misc");                                    \
    add_root<ns::bits, OFFSET>(p + "bits");                                    \
    add_root<ns::multi, OFFSET>(p + "multi");                                  \
    add_root<ns::members_t, OFFSET>(p + "members_t");                          \
    add_root<ns::derived_t, OFFSET>(p + "derived_t");                          \
    add_root<ns::unique_tree, OFFSET>(p + "unique_tree");                      \
    add_root<ns::keyed, OFFSET>(p + "keyed");                                  \
                                                                               \
    add_hash<ns::inner>(p + "inner");                                          \
    add_hash<ns::graph_node>(p + "graph_node");                                \
    add_hash<ns::parent_t>(p + "parent_t");                                    \
    add_hash<data::string>(p + "string");                                      \
    add_hash<data::string_view>(p + "string_view");                            \
    add_hash<data::u16string>(p + "u16string");                                \
    add_hash<data::vector<std::int32_t>>(p + "vector<i32>");                   \
    add_hash<data::vector<ns::inner>>(p + "vector<inner>");                    \
    add_hash<data::indexed_vector<std::int32_t>>(p + "indexed_vector<i32>");   \
    add_hash<data::vector<data::vector<std::uint16_t>>>(p + "vector<vector>"); \
    add_hash<data::ptr<ns::graph_node>>(p + "ptr<graph_node>");                \
    add_hash<data::unique_ptr<ns::graph_node>>(p + "unique_ptr<graph_node>");  \
    add_hash<data::hash_map<data::string, std::int64_t>>(p + "hash_map");      \
    add_hash<data::hash_set<std::uint32_t>>(p + "hash_set");                   \
    add_hash<data::array<std::int32_t, 3>>(p + "array<i32,3>");                \
    add_hash<cista::optional<data::string>>(p + "optional<string>");           \
    add_hash<data::variant<std::int32_t, data::string, ns::inner>>(p +         \
                                                                   "variant"); \
    add_hash<data::bitvec>(p + "bitvec");                                      \
    add_hash<data::vecvec<std::uint32_t, char>>(p + "vecvec");                 \
    add_hash<data::mutable_fws_multimap<std::uint32_t, std::int32_t>>(         \
        p + "mutable_fws_multimap");                                           \
    add_hash<data::nvec<std::uint32_t, std::int32_t, 2>>(p + "nvec");          \
  }

void register_all() {
  static auto done = false;
  if (done) {
    return;
  }
  done = true;

  // Types that do not depend on the namespace.
  add_hash<std::int8_t>("int8");
  add_hash<std::uint8_t>("uint8");
  add_hash<std::int16_t>("int16");
  add_hash<std::uint16_t>("uint16");
  add_hash<std::int32_t>("int32");
  add_hash<std::uint32_t>("uint32");
  add_hash<std::int64_t>("int64");
  add_hash<std::uint64_t>("uint64");
  add_hash<bool>("bool");
  add_hash<char>("char");
  add_hash<float>("float");
  add_hash<double>("double");
  add_hash<golden::color>("color");
  add_hash<golden::unscoped_e>("unscoped_e");
  add_hash<golden::anon_e>("anon_e");
  add_hash<golden::tmpl_holder<int>::nested_e>("nested_e");
  add_hash<cista::bitset<100>>("bitset<100>");
  add_hash<cista::strong<std::int32_t, golden::tag_a>>("strong");
  add_hash<cista::pair<std::int32_t, double>>("pair");
  add_hash<cista::tuple<std::int32_t, double>>("tuple");
  add_hash<std::chrono::seconds>("seconds");
  add_hash<std::chrono::time_point<std::chrono::system_clock,
                                   std::chrono::milliseconds>>("time_point");

#ifndef CISTA_TEST_NO_RAW_SERIALIZATION
  GOLDEN_REGISTER(raw, false)
#endif
  GOLDEN_REGISTER(offset, true)
}

// ---- file format
// --------------------------------------------------------------- buffers.bin:
// repeated records of
//   u32 name length, name bytes, u64 data length, data bytes (little endian).

void put_u32(std::ofstream& out, std::uint32_t v) {
  for (auto i = 0U; i != 4U; ++i) {
    out.put(static_cast<char>((v >> (8U * i)) & 0xFFU));
  }
}

void put_u64(std::ofstream& out, std::uint64_t v) {
  for (auto i = 0U; i != 8U; ++i) {
    out.put(static_cast<char>((v >> (8U * i)) & 0xFFU));
  }
}

std::uint64_t get_le(bytes const& b, std::size_t& pos, unsigned const n) {
  REQUIRE(pos + n <= b.size());
  auto v = std::uint64_t{0U};
  for (auto i = 0U; i != n; ++i) {
    v |= static_cast<std::uint64_t>(b[pos + i]) << (8U * i);
  }
  pos += n;
  return v;
}

bytes read_file(std::string const& path) {
  std::ifstream in{path, std::ios::binary};
  REQUIRE_MESSAGE(in.good(), "cannot open " << path);
  return bytes{std::istreambuf_iterator<char>{in},
               std::istreambuf_iterator<char>{}};
}

std::map<std::string, bytes> read_buffers() {
  auto const file = read_file(golden_path("buffers.bin"));
  auto records = std::map<std::string, bytes>{};
  auto pos = std::size_t{0U};
  while (pos != file.size()) {
    auto const name_len = static_cast<std::size_t>(get_le(file, pos, 4U));
    REQUIRE(pos + name_len <= file.size());
    auto const name =
        std::string{reinterpret_cast<char const*>(&file[pos]), name_len};
    pos += name_len;
    auto const data_len = static_cast<std::size_t>(get_le(file, pos, 8U));
    REQUIRE(pos + data_len <= file.size());
    records.emplace(name,
                    bytes{file.begin() + static_cast<long>(pos),
                          file.begin() + static_cast<long>(pos + data_len)});
    pos += data_len;
  }
  return records;
}

constexpr bool golden_applies() {
  // The corpus pins the 64 bit offset_t, little endian host layout.
  return sizeof(cista::offset_t) == 8U && sizeof(void*) == 8U &&
         cista::endian_conversion_necessary<cista::mode::NONE>() == false;
}

// The corpus was written by GCC. Canonical type names come from
// __PRETTY_FUNCTION__ and are spelled differently by other compilers
// ("long int" / "long", std::ratio and clock names), and they enter the type
// hashes of enums, floats, chrono types and strong tags. So other compilers
// check only the buffers that carry no type hash.
constexpr bool golden_reference_compiler() {
#if defined(__GNUC__) && !defined(__clang__)
  return true;
#else
  return false;
#endif
}

bool is_versioned_record(std::string const& name) {
  return name.find("VERSION") != std::string::npos;
}

}  // namespace

TEST_CASE("golden type hashes") {
  if (!golden_applies() || !golden_reference_compiler()) {
    return;
  }
  register_all();

  auto lines = std::vector<std::string>{};
  for (auto const& e : hash_entries()) {
    lines.push_back(e.line_());
    e.check_ct_();
  }

  if (golden_write_mode()) {
    std::ofstream out{golden_path("hashes.txt")};
    REQUIRE(out.good());
    out << "# name type_hash static_type_hash canonical_type_str\n";
    for (auto const& l : lines) {
      out << l << '\n';
    }
    return;
  }

  std::ifstream in{golden_path("hashes.txt")};
  REQUIRE_MESSAGE(in.good(), "cannot open " << golden_path("hashes.txt"));
  auto golden = std::map<std::string, std::string>{};
  auto line = std::string{};
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    golden.emplace(line.substr(0, line.find(' ')), line);
  }

  for (auto const& l : lines) {
    auto const name = l.substr(0, l.find(' '));
    auto const it = golden.find(name);
    INFO(name);
    REQUIRE(it != end(golden));
    CHECK(it->second == l);
  }
  CHECK(golden.size() == lines.size());
}

TEST_CASE("golden buffers") {
  if (!golden_applies()) {
    return;
  }
  register_all();

  if (golden_write_mode()) {
    REQUIRE(heap_is_deterministic());
    std::ofstream out{golden_path("buffers.bin"), std::ios::binary};
    REQUIRE(out.good());
    for (auto const& e : buffer_entries()) {
      auto const b = e.write_();
      put_u32(out, static_cast<std::uint32_t>(e.name_.size()));
      out.write(e.name_.data(), static_cast<std::streamsize>(e.name_.size()));
      put_u64(out, b.size());
      out.write(reinterpret_cast<char const*>(b.data()),
                static_cast<std::streamsize>(b.size()));
    }
    return;
  }

  auto const golden = read_buffers();
  for (auto const& e : buffer_entries()) {
    if (!golden_reference_compiler() && is_versioned_record(e.name_)) {
      continue;
    }
    auto const it = golden.find(e.name_);
    INFO(e.name_);
    REQUIRE(it != end(golden));
    e.check_(it->second);
  }
  CHECK(golden.size() == buffer_entries().size());
}
