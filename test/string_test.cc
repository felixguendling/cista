#include <iostream>
#include <vector>

#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/string.h"
#include "cista/containers/vector.h"
#include "cista/hash.h"
#include "cista/serialization.h"
#endif

using cista::raw::string;

constexpr auto const CORNER_CASE_SHORT_14 = "01234567891234";
constexpr auto const CORNER_CASE_SHORT_15 = "012345678912345";
constexpr auto const CORNER_CASE_LONG_16 = "0123456789123456";
constexpr auto const LONG_STR = "hello world hello world";
constexpr auto const SHORT_STR = "hello world";

TEST_CASE("self assignment") {
  // case short string
  cista::raw::string test_short{"test_short"};
  std::string output_short_pre{test_short};
  test_short = test_short;
  std::string output_short_post{test_short};
  // test_short is empty now
  CHECK(output_short_pre == output_short_post);

  // case long string
  cista::raw::string test_long{"test_long_12345678901234567890123456789012"};
  std::string output_long_pre{test_long};
  test_long = test_long;
  std::string output_long_post{test_long};
  // test_long is filled with 0x01 now
  CHECK(output_long_pre == output_long_post);
}

TEST_CASE("string init") {
  auto s = string{};
  CHECK(!s.is_short());
  CHECK(s.size() == 0);
  CHECK(s.data() == nullptr);
}

TEST_CASE("string long short corner 14") {
  auto s = string{CORNER_CASE_SHORT_14, string::owning};
  CHECK(s.is_short());
  CHECK(s.size() == std::strlen(CORNER_CASE_SHORT_14));
  CHECK(s.view() == CORNER_CASE_SHORT_14);
}

TEST_CASE("string erase") {
  auto uut = std::vector<cista::generic_string<char const*>>{};
  auto ref = std::vector<std::string>{};
  for (auto const s :
       {CORNER_CASE_SHORT_14, CORNER_CASE_SHORT_15, CORNER_CASE_LONG_16}) {
    auto x = cista::generic_string{
        s, cista::generic_string<char const*>::non_owning};
    x.erase(3, 7);
    uut.emplace_back(std::move(x));

    auto y = std::string{s};
    y.erase(3, 7);
    ref.emplace_back(std::move(y));
  }

  for (auto i = 0U; i != ref.size(); ++i) {
    CHECK(ref[i] == uut[i].view());
  }
}

TEST_CASE("string long short corner 15") {
  auto s = string{CORNER_CASE_SHORT_15, string::owning};
  CHECK(s.is_short());
  CHECK(s.size() == std::strlen(CORNER_CASE_SHORT_15));
  CHECK(s.view() == CORNER_CASE_SHORT_15);
}

TEST_CASE("string long short corner 16") {
  auto s = string{CORNER_CASE_LONG_16, string::owning};
  CHECK(!s.is_short());
  CHECK(s.size() == std::strlen(CORNER_CASE_LONG_16));
  CHECK(s.view() == CORNER_CASE_LONG_16);
}

TEST_CASE("string long short") {
  auto s = string{SHORT_STR, string::owning};
  CHECK(s.view() == SHORT_STR);
  CHECK(s.is_short());

  s.set_owning(CORNER_CASE_LONG_16);
  CHECK(!s.is_short());
  CHECK(s.view() == CORNER_CASE_LONG_16);

  s.set_owning(LONG_STR);
  CHECK(!s.is_short());
  CHECK(s.view() == LONG_STR);
}

TEST_CASE("string dealloc long to short") {
  string s = "one two";
  CHECK(s.size() == std::strlen("one two"));
  CHECK(s.is_short());
  s.set_non_owning("");
}

TEST_CASE("string copy assign and copy construct") {
  auto s0 = string{LONG_STR, string::owning};
  auto s1 = string{s0};
  CHECK(s0 == s1);
  CHECK(s1.view() == LONG_STR);

  string s2;
  s2 = s0;
  CHECK(s0 == s2);
  CHECK(s2.view() == LONG_STR);
}

TEST_CASE("offset string move preserves non owning source") {
  auto const external = std::string{"non owning external string storage"};
  auto s0 = cista::offset::generic_string{external,
                                          cista::offset::string::non_owning};

  auto s1 = std::move(s0);

  CHECK(s0.data() == external.data());
  CHECK(s0.view() == external);
  CHECK(s1.data() == external.data());
  CHECK(s1.view() == external);
}

TEST_CASE("string hash") {
  auto str = string{""};
  auto h = cista::hash(str, cista::BASE_HASH);
  CHECK(cista::BASE_HASH == h);
}

TEST_CASE("string starts_with") {
  string s = "abacaba";

  CHECK(s.starts_with("abac") == true);
  CHECK(s.starts_with("abacaba") == true);
  CHECK(s.starts_with("abacaba_") == false);
  CHECK(s.starts_with("a") == true);
  CHECK(s.starts_with("") == true);
  CHECK(s.starts_with("abad") == false);

  CHECK(s.starts_with(string{"abac"}) == true);
  CHECK(s.starts_with(string{"abacaba"}) == true);
  CHECK(s.starts_with(string{"abacaba_"}) == false);
  CHECK(s.starts_with(string{"a"}) == true);
  CHECK(s.starts_with(string{""}) == true);
  CHECK(s.starts_with(string{"abad"}) == false);

  CHECK(s.starts_with(std::string{"abac"}) == true);
  CHECK(s.starts_with(std::string{"abacaba"}) == true);
  CHECK(s.starts_with(std::string{"abacaba_"}) == false);
  CHECK(s.starts_with(std::string{"a"}) == true);
  CHECK(s.starts_with(std::string{""}) == true);
  CHECK(s.starts_with(std::string{"\0", 1}) == false);
  CHECK(s.starts_with(std::string{"abad"}) == false);

  CHECK(s.starts_with(std::string_view{"abac"}) == true);
  CHECK(s.starts_with(std::string_view{"abacaba"}) == true);
  CHECK(s.starts_with(std::string_view{"abacaba_"}) == false);
  CHECK(s.starts_with(std::string_view{"a"}) == true);
  CHECK(s.starts_with(std::string_view{""}) == true);
  CHECK(s.starts_with(std::string_view{"\0", 1}) == false);
  CHECK(s.starts_with(std::string_view{"abad"}) == false);

  CHECK(s.starts_with('a') == true);
  CHECK(s.starts_with('b') == false);
  CHECK(s.starts_with('\0') == false);
}

TEST_CASE("string ends_with") {
  string s = "abacaba";

  CHECK(s.ends_with("caba") == true);
  CHECK(s.ends_with("abacaba") == true);
  CHECK(s.ends_with("abacaba_") == false);
  CHECK(s.ends_with("a") == true);
  CHECK(s.ends_with("") == true);
  CHECK(s.ends_with("daba") == false);

  CHECK(s.ends_with(string{"caba"}) == true);
  CHECK(s.ends_with(string{"abacaba"}) == true);
  CHECK(s.ends_with(string{"abacaba_"}) == false);
  CHECK(s.ends_with(string{"a"}) == true);
  CHECK(s.ends_with(string{""}) == true);
  CHECK(s.ends_with(string{"daba"}) == false);

  CHECK(s.ends_with(std::string{"caba"}) == true);
  CHECK(s.ends_with(std::string{"abacaba"}) == true);
  CHECK(s.ends_with(std::string{"abacaba_"}) == false);
  CHECK(s.ends_with(std::string{"a"}) == true);
  CHECK(s.ends_with(std::string{""}) == true);
  CHECK(s.ends_with(std::string{"\0", 1}) == false);
  CHECK(s.ends_with(std::string{"daba"}) == false);

  CHECK(s.ends_with(std::string_view{"caba"}) == true);
  CHECK(s.ends_with(std::string_view{"abacaba"}) == true);
  CHECK(s.ends_with(std::string_view{"abacaba_"}) == false);
  CHECK(s.ends_with(std::string_view{"a"}) == true);
  CHECK(s.ends_with(std::string_view{""}) == true);
  CHECK(s.ends_with(std::string_view{"\0", 1}) == false);
  CHECK(s.ends_with(std::string_view{"daba"}) == false);

  CHECK(s.ends_with('a') == true);
  CHECK(s.ends_with('b') == false);
  CHECK(s.ends_with('\0') == false);
}

using cista::raw::u16string;
using cista::raw::u16string_view;

const auto constexpr U16STR_SHORT = u"0123";
const auto constexpr U16STR_SHORT_CORNER_CASE = u"0123456";
const auto constexpr U16STR_LONG_CORNER_CASE = u"01234567";
const auto constexpr U16STR_LONG = u"0123456789ABCDEF\xD83D\xDCBB";

TEST_CASE("u16string long short") {
  u16string s[] = {u"", U16STR_SHORT, U16STR_SHORT_CORNER_CASE,
                   U16STR_LONG_CORNER_CASE, U16STR_LONG};

  CHECK(!s[0].is_short());
  CHECK(s[0].size() == 0);
  CHECK(s[0].data() == nullptr);

  CHECK(s[1].is_short());
  CHECK(s[1].size() == 4);
  CHECK(s[1].view() == U16STR_SHORT);

  CHECK(s[2].is_short());
  CHECK(s[2].size() == 7);
  CHECK(s[2].view() == U16STR_SHORT_CORNER_CASE);

  CHECK(!s[3].is_short());
  CHECK(s[3].size() == 8);
  CHECK(s[3].view() == U16STR_LONG_CORNER_CASE);

  CHECK(!s[4].is_short());
  CHECK(s[4].size() == 18);
  CHECK(s[4].view() == U16STR_LONG);
}

TEST_CASE("u16string copy") {
  u16string s, s_s{U16STR_SHORT}, s_l{U16STR_LONG};
  u16string_view sv_s{U16STR_SHORT}, sv_l{U16STR_LONG};

  s = U16STR_SHORT;
  CHECK(s.view() == U16STR_SHORT);

  s = U16STR_LONG;
  CHECK(s.view() == U16STR_LONG);

  s = s_s;
  CHECK(s == s_s);
  CHECK(s.view() == U16STR_SHORT);

  s = s_l;
  CHECK(s == s_l);
  CHECK(s.view() == U16STR_LONG);

  s = sv_s;
  CHECK(s == sv_s);
  CHECK(s.view() == U16STR_SHORT);

  s = sv_l;
  CHECK(s == sv_l);
  CHECK(s.view() == U16STR_LONG);
}

TEST_CASE("u16string erase") {
  u16string s[] = {U16STR_SHORT, U16STR_SHORT_CORNER_CASE,
                   U16STR_LONG_CORNER_CASE, U16STR_LONG};
  std::u16string ref[] = {U16STR_SHORT, U16STR_SHORT_CORNER_CASE,
                          U16STR_LONG_CORNER_CASE, U16STR_LONG};

  for (u16string::msize_t i = 0; i < 4; ++i) {
    s[i].erase(1, i + 2);
    ref[i].erase(1, i + 2);
    CHECK(s[i] == ref[i]);
  }

  for (u16string::msize_t i = 0; i < 4; ++i) {
    s[i].erase(0, s[i].size());
    CHECK(s[i].empty());
  }
}

TEST_CASE("u16string starts_with") {
  u16string s[] = {U16STR_SHORT, U16STR_SHORT_CORNER_CASE,
                   U16STR_LONG_CORNER_CASE, U16STR_LONG};

  for (auto i = 1; i < 4; ++i) {
    CHECK(s[i].starts_with(s[i - 1]));
  }
  for (auto i = 1; i < 4; ++i) {
    CHECK(!s[i - 1].starts_with(s[i]));
  }
  for (auto i = 0; i < 4; ++i) {
    CHECK(s[i].starts_with(u'0'));
    CHECK(!s[i].starts_with(u'A'));
  }
}

TEST_CASE("u16string ends_with") {
  u16string s[] = {U16STR_SHORT, U16STR_SHORT_CORNER_CASE,
                   U16STR_LONG_CORNER_CASE, U16STR_LONG};

  CHECK(s[0].ends_with(U16STR_SHORT));
  CHECK(s[0].ends_with(u"123"));
  CHECK(s[0].ends_with(u'3'));
  CHECK(!s[0].ends_with(u"01234"));
  CHECK(!s[0].ends_with(u'A'));

  CHECK(s[1].ends_with(U16STR_SHORT_CORNER_CASE));
  CHECK(s[1].ends_with(u"456"));
  CHECK(s[1].ends_with(u'6'));
  CHECK(!s[1].ends_with(u"01234567"));
  CHECK(!s[1].ends_with(u'A'));

  CHECK(s[2].ends_with(U16STR_LONG_CORNER_CASE));
  CHECK(s[2].ends_with(u"567"));
  CHECK(s[2].ends_with(u'7'));
  CHECK(!s[2].ends_with(u"012345677"));
  CHECK(!s[2].ends_with(u'A'));

  CHECK(s[3].ends_with(U16STR_LONG));
  CHECK(s[3].ends_with(u"F\xD83D\xDCBB"));
  CHECK(s[3].ends_with(u'\xDCBB'));
  CHECK(!s[3].ends_with(u'A'));
}

using cista::raw::u32string;
using cista::raw::u32string_view;

const auto constexpr U32STR_SHORT = U"01";
const auto constexpr U32STR_SHORT_CORNER_CASE = U"012";
const auto constexpr U32STR_LONG_CORNER_CASE = U"0123";
const auto constexpr U32STR_LONG = U"0123456789ABCDEF\U0001F4BB";

TEST_CASE("u32string long short") {
  u32string s[] = {U"", U32STR_SHORT, U32STR_SHORT_CORNER_CASE,
                   U32STR_LONG_CORNER_CASE, U32STR_LONG};

  CHECK(!s[0].is_short());
  CHECK(s[0].size() == 0);
  CHECK(s[0].data() == nullptr);

  CHECK(s[1].is_short());
  CHECK(s[1].size() == 2);
  CHECK(s[1].view() == U32STR_SHORT);

  CHECK(s[2].is_short());
  CHECK(s[2].size() == 3);
  CHECK(s[2].view() == U32STR_SHORT_CORNER_CASE);

  CHECK(!s[3].is_short());
  CHECK(s[3].size() == 4);
  CHECK(s[3].view() == U32STR_LONG_CORNER_CASE);

  CHECK(!s[4].is_short());
  CHECK(s[4].size() == 17);
  CHECK(s[4].view() == U32STR_LONG);
}

TEST_CASE("u32string copy") {
  u32string s, s_s{U32STR_SHORT}, s_l{U32STR_LONG};
  u32string_view sv_s{U32STR_SHORT}, sv_l{U32STR_LONG};

  s = U32STR_SHORT;
  CHECK(s.view() == U32STR_SHORT);

  s = U32STR_LONG;
  CHECK(s.view() == U32STR_LONG);

  s = s_s;
  CHECK(s == s_s);
  CHECK(s.view() == U32STR_SHORT);

  s = s_l;
  CHECK(s == s_l);
  CHECK(s.view() == U32STR_LONG);

  s = sv_s;
  CHECK(s == sv_s);
  CHECK(s.view() == U32STR_SHORT);

  s = sv_l;
  CHECK(s == sv_l);
  CHECK(s.view() == U32STR_LONG);
}

TEST_CASE("u32string erase") {
  u32string s[] = {U32STR_SHORT, U32STR_SHORT_CORNER_CASE,
                   U32STR_LONG_CORNER_CASE, U32STR_LONG};
  std::u32string ref[] = {U32STR_SHORT, U32STR_SHORT_CORNER_CASE,
                          U32STR_LONG_CORNER_CASE, U32STR_LONG};

  for (u32string::msize_t i = 0; i < 4; ++i) {
    s[i].erase(1, i + 1);
    ref[i].erase(1, i + 1);
    CHECK(s[i] == ref[i]);
  }

  for (u32string::msize_t i = 0; i < 4; ++i) {
    s[i].erase(0, s[i].size());
    CHECK(s[i].empty());
  }
}

TEST_CASE("u32string starts_with") {
  u32string s[] = {U32STR_SHORT, U32STR_SHORT_CORNER_CASE,
                   U32STR_LONG_CORNER_CASE, U32STR_LONG};

  for (auto i = 1; i < 4; ++i) {
    CHECK(s[i].starts_with(s[i - 1]));
  }
  for (auto i = 1; i < 4; ++i) {
    CHECK(!s[i - 1].starts_with(s[i]));
  }
  for (auto i = 0; i < 4; ++i) {
    CHECK(s[i].starts_with(U'0'));
    CHECK(!s[i].starts_with(U'A'));
  }
}

TEST_CASE("u32string ends_with") {
  u32string s[] = {U32STR_SHORT, U32STR_SHORT_CORNER_CASE,
                   U32STR_LONG_CORNER_CASE, U32STR_LONG};

  CHECK(s[0].ends_with(U32STR_SHORT));
  CHECK(s[0].ends_with(U'1'));
  CHECK(!s[0].ends_with(U"012"));
  CHECK(!s[0].ends_with(U'A'));

  CHECK(s[1].ends_with(U32STR_SHORT_CORNER_CASE));
  CHECK(s[1].ends_with(U"12"));
  CHECK(s[1].ends_with(U'2'));
  CHECK(!s[1].ends_with(U"0123"));
  CHECK(!s[1].ends_with(U'A'));

  CHECK(s[2].ends_with(U32STR_LONG_CORNER_CASE));
  CHECK(s[2].ends_with(U"123"));
  CHECK(s[2].ends_with(U'3'));
  CHECK(!s[2].ends_with(U"01234"));
  CHECK(!s[2].ends_with(U'A'));

  CHECK(s[3].ends_with(U32STR_LONG));
  CHECK(s[3].ends_with(U"EF\U0001F4BB"));
  CHECK(s[3].ends_with(U'\U0001F4BB'));
  CHECK(!s[3].ends_with(U'A'));
}

TEST_CASE("erase heap string until empty then serialize") {
  namespace data = cista::offset;
  constexpr auto const MODE =
      cista::mode::WITH_INTEGRITY | cista::mode::DEEP_CHECK;

  auto v = data::vector<data::string>{};
  v.emplace_back(LONG_STR);
  v.emplace_back(LONG_STR);
  v[1].erase(0U, v[1].size());
  REQUIRE(!v[1].is_short());
  REQUIRE(v[1].empty());

  auto const buf = cista::serialize<MODE>(v);
  auto const* copy = cista::deserialize<data::vector<data::string>, MODE>(buf);
  REQUIRE(copy->size() == 2U);
  CHECK((*copy)[0] == LONG_STR);
  CHECK((*copy)[1].empty());
}

// The assigned characters are stored in the string itself. They have to be read
// before the old content is freed (long) or zeroed out (short).
TEST_CASE("assign a part of the string to itself") {
  // Heap -> heap: 40 characters without the first 5.
  auto const digits = std::string{"0123456789012345678901234567890123456789"};
  auto s = string{digits};
  s = s.view().substr(5U);
  CHECK(s.view() == digits.substr(5U));

  // Heap -> inline storage.
  s = s.view().substr(0U, 4U);
  CHECK(s.is_short());
  CHECK(s == "5678");

  // Inline storage -> inline storage, as view and as C string.
  s = s.view().substr(1U);
  CHECK(s == "678");
  s = string{"hello"};
  s = s.data() + 1U;
  CHECK(s == "ello");

  // Nothing remains.
  s = s.view().substr(4U);
  CHECK(s.empty());

  // No characters at all.
  s = string{digits};
  s.set_owning(nullptr, 5U);
  CHECK(s.empty());

  // The same with a character type of more than one byte.
  auto u = cista::raw::u32string{U"0123456789"};
  u = u.view().substr(8U);
  CHECK(u.view() == U"89");
}

// A string_view stores short strings (up to 15 characters) inline. So the new
// value can also refer to its own storage.
TEST_CASE("assign a part of a short string view to itself") {
  auto s = cista::raw::string_view{"hello"};
  REQUIRE(s.is_short());
  s = s.view().substr(1U);
  CHECK(s.view() == "ello");

  // Long views refer to the original characters.
  auto l = cista::raw::string_view{LONG_STR};
  l = l.view().substr(1U);
  CHECK(l.view() == std::string_view{LONG_STR}.substr(1U));
}

// Short strings (up to 15 characters) are stored inline without their length:
// they end at the first zero. So a short string that contains a zero has to be
// stored like a long one.
TEST_CASE("short string with a zero inside") {
  auto const a = std::string{"a\0b", 3U};
  auto const b = std::string{"a\0c", 3U};

  auto s = string{a};
  CHECK(!s.is_short());
  CHECK(s.size() == 3U);
  CHECK(s.view() == a);
  CHECK(s != string{b});
  CHECK(cista::hashing<string>{}(s) != cista::hashing<string>{}(string{b}));

  // Copy and move.
  auto const copy = s;
  CHECK(copy.view() == a);
  auto const moved = std::move(s);
  CHECK(moved.view() == a);

  // A zero at the end is part of the string, too.
  CHECK(string{std::string_view{"ab\0", 3U}}.size() == 3U);

  // A view refers to the original characters.
  auto const v = cista::raw::string_view{a};
  CHECK(v.view() == a);
  CHECK(v.data() == a.data());

  // Without a zero, short strings are still stored inline.
  CHECK(string{"ab"}.is_short());

  // Save and load.
  auto const x = cista::offset::string{a};
  auto buf = cista::serialize(x);
  CHECK(cista::deserialize<cista::offset::string>(buf)->view() == a);
}

TEST_CASE("string resize") {
  // Empty -> grow with non-zero char stays inline up to short_length_limit.
  auto s = string{};
  s.resize(0U);
  CHECK(s.empty());
  CHECK(s.data() == nullptr);

  s.resize(5U, 'a');
  CHECK(s.is_short());
  CHECK(s.size() == 5U);
  CHECK(s.view() == "aaaaa");

  s.resize(15U, 'b');
  CHECK(s.is_short());
  CHECK(s.size() == 15U);
  CHECK(s.view() == "aaaaabbbbbbbbbb");

  s.resize(7U);
  CHECK(s.is_short());
  CHECK(s.size() == 7U);
  CHECK(s.view() == "aaaaabb");

  s.resize(20U, 'c');
  CHECK(!s.is_short());
  CHECK(s.size() == 20U);
  CHECK(s.view() == "aaaaabbccccccccccccc");

  s.resize(40U, 'd');
  CHECK(!s.is_short());
  CHECK(s.size() == 40U);
  CHECK(s.view() == "aaaaabbcccccccccccccdddddddddddddddddddd");

  s.resize(10U);
  CHECK(s.size() == 10U);
  CHECK(s.view() == "aaaaabbccc");

  // Grow from shrunk heap back within inline limit with non-zero char.
  s.resize(12U, 'e');
  CHECK(s.is_short());
  CHECK(s.size() == 12U);
  CHECK(s.view() == "aaaaabbcccee");

  s.resize(0U);
  CHECK(s.empty());
  CHECK(!s.is_short());
  CHECK(s.data() == nullptr);
}

TEST_CASE("string resize with default zero char") {
  // Default fill is '\0': keep on heap so size() stays exact.
  auto s = string{};
  s.resize(8U);
  CHECK(!s.is_short());
  CHECK(s.size() == 8U);
  CHECK(s.view() == std::string_view{"\0\0\0\0\0\0\0\0", 8U});

  // Callback-style buffer fill (e.g. ImGui InputTextCallback).
  std::memcpy(s.data(), "hello", 5U);
  s.resize(5U);
  CHECK(s.size() == 5U);
  CHECK(s.view() == "hello");

  auto short_s = string{"abc"};
  REQUIRE(short_s.is_short());
  short_s.resize(6U);
  CHECK(!short_s.is_short());
  CHECK(short_s.size() == 6U);
  CHECK(short_s.view() == std::string_view{"abc\0\0\0", 6U});

  short_s.resize(10U, 'x');
  CHECK(!short_s.is_short());
  CHECK(short_s.size() == 10U);
  CHECK(short_s.view() == std::string_view{"abc\0\0\0xxxx", 10U});

  // After shrinking past the NUL, growing with non-zero fits inline again.
  short_s.resize(3U);
  CHECK(short_s.view() == "abc");
  short_s.resize(5U, 'z');
  CHECK(short_s.is_short());
  CHECK(short_s.view() == "abczz");
}

TEST_CASE("string resize non-owning generic_string") {
  auto external = std::string{"01234567890123456789"};
  auto s = cista::raw::generic_string{external,
                                      cista::raw::generic_string::non_owning};
  REQUIRE(!s.is_short());
  REQUIRE(s.data() == external.data());

  s.resize(static_cast<cista::raw::generic_string::msize_t>(external.size()));
  CHECK(s.data() != external.data());
  CHECK(s.view() == external);
  s[0] = 'X';
  CHECK(external[0] == '0');

  auto s2 = cista::raw::generic_string{external,
                                       cista::raw::generic_string::non_owning};
  s2.resize(5U);
  CHECK(s2.view() == "01234");
  CHECK(s2.data() != external.data());
  CHECK(external == "01234567890123456789");

  auto s3 = cista::raw::generic_string{external,
                                       cista::raw::generic_string::non_owning};
  s3.resize(24U, '!');
  CHECK(s3.view() == "01234567890123456789!!!!");
  CHECK(s3.data() != external.data());
  CHECK(external == "01234567890123456789");
}

TEST_CASE("offset string resize and serialize") {
  namespace data = cista::offset;
  constexpr auto const MODE =
      cista::mode::WITH_INTEGRITY | cista::mode::DEEP_CHECK;

  auto v = data::vector<data::string>{};
  v.emplace_back();
  v.back().resize(6U, 'a');

  v.emplace_back("hello");
  v.back().resize(24U, '!');

  v.emplace_back(LONG_STR);
  v.back().resize(5U);

  v.emplace_back("ab");
  v.back().resize(5U);

  auto const buf = cista::serialize<MODE>(v);
  auto const* copy = cista::deserialize<data::vector<data::string>, MODE>(buf);
  REQUIRE(copy->size() == 4U);
  CHECK((*copy)[0].view() == "aaaaaa");
  CHECK((*copy)[1].view() == "hello!!!!!!!!!!!!!!!!!!!");
  CHECK((*copy)[2].view() == "hello");
  CHECK((*copy)[3].view() == std::string_view{"ab\0\0\0", 5U});
}

TEST_CASE("u16string and u32string resize") {
  auto s16 = u16string{u"abc"};
  s16.resize(7U, u'x');
  CHECK(s16.is_short());
  CHECK(s16.view() == u"abcxxxx");
  s16.resize(10U, u'y');
  CHECK(!s16.is_short());
  CHECK(s16.view() == u"abcxxxxyyy");
  s16.resize(2U);
  CHECK(s16.view() == u"ab");

  auto s32 = u32string{U"a"};
  s32.resize(3U, U'b');
  CHECK(s32.is_short());
  CHECK(s32.view() == U"abb");
  s32.resize(5U, U'c');
  CHECK(!s32.is_short());
  CHECK(s32.view() == U"abbcc");
  s32.resize(0U);
  CHECK(s32.empty());
}
