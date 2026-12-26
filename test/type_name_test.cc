#include "doctest.h"

#include <cstring>
#include <string>
#include <string_view>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/hash.h"
#include "cista/type_hash/type_name.h"
#endif

#ifdef _MSC_VER
TEST_CASE("canonicalize type name test") {
  std::string msvc =
      R"(struct cista::basic_vector<struct cista::basic_unique_ptr<struct graphns::offset::node,struct cista::offset_ptr<struct graphns::offset::node> >,struct cista::offset_ptr<struct cista::basic_unique_ptr<struct graphns::offset::node,struct cista::offset_ptr<struct graphns::offset::node> > >,unsigned int>)";

  std::string clang =
      R"(cista::basic_vector<cista::basic_unique_ptr<graphns::offset::node, cista::offset_ptr<graphns::offset::node> >, cista::offset_ptr<cista::basic_unique_ptr<graphns::offset::node, cista::offset_ptr<graphns::offset::node> > >, unsigned int>)";

  std::string gcc =
      R"(cista::basic_vector<cista::basic_unique_ptr<graphns::offset::node, cista::offset_ptr<graphns::offset::node> >, cista::offset_ptr<cista::basic_unique_ptr<graphns::offset::node, cista::offset_ptr<graphns::offset::node> > >, unsigned int>)";

  cista::canonicalize_type_name(msvc);
  cista::canonicalize_type_name(clang);
  cista::canonicalize_type_name(gcc);

  CHECK(clang == gcc);
  CHECK(clang == msvc);

  CHECK(13128622470683179033ULL == cista::hash(msvc));
  CHECK(13128622470683179033ULL == cista::hash(clang));
  CHECK(13128622470683179033ULL == cista::hash(gcc));
}
#endif

namespace {

// The definition of the canonical form: one text after the other is removed
// from the whole name.
std::string remove_one_after_the_other(std::string s) {
  for (auto const* const text :
       {"{anonymous}::", "(anonymous namespace)::", "`anonymous-namespace'::",
        "struct", "const", " "}) {
    for (auto i = s.find(text); i != std::string::npos; i = s.find(text, i)) {
      s.erase(i, std::strlen(text));
    }
  }
  return s;
}

// Checks s and s followed by up to n more pieces.
void check_canonical_form(std::string const& s, unsigned const n) {
  // Whole texts, and parts that become a text (or not) when something between
  // them is removed.
  constexpr std::string_view const pieces[] = {
      "struct", "const",      " ",        "str",    "uct",
      "con",    "st",         "s",        "{anony", "mous}::",
      "{",      "(anonymous", "space)::", " name",  "`anonymous-namespace'::",
      "x::y"};

  auto canonical = s;
  cista::canonicalize_type_name(canonical);
  if (auto const expected = remove_one_after_the_other(s);
      canonical != expected) {
    CAPTURE(s);
    CHECK(canonical == expected);
  }
  for (auto i = std::size_t{0U}; n != 0U && i != std::size(pieces); ++i) {
    check_canonical_form(s + std::string{pieces[i]}, n - 1U);
  }
}

}  // namespace

TEST_CASE("canonical type names are exact") {
  check_canonical_form("", 4U);

  auto name =
      std::string{"construct<struct a, b const*, (anonymous namespace)::c>"};
  cista::canonicalize_type_name(name);
  CHECK(name == "con<a,b*,c>");
}
