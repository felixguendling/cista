// Included twice by fixture.h, with GOLDEN_NS = raw and GOLDEN_NS = offset.
// No include guard on purpose.

namespace golden {
namespace GOLDEN_NS {

namespace data = cista::GOLDEN_NS;

// ---- types ------------------------------------------------------------------

struct empty {};

struct scalars {
  std::int64_t i64;
  std::uint64_t u64;
  std::int32_t i32;
  std::uint32_t u32;
  std::int16_t i16;
  std::uint16_t u16;
  std::int8_t i8;
  std::uint8_t u8;
  bool b;
  char c;
};

struct floats {
  double d;
  float f;
  std::int32_t i;
};

struct enums {
  unscoped_e ue;
  typename tmpl_holder<int>::nested_e ne;
  std::int16_t i16;
  color c;
  std::uint8_t filler;
};

struct inner {
  std::int32_t a;
  std::int32_t b;
  data::string s;
};

struct nested {
  inner i;
  data::vector<inner> v;
  std::int64_t x;
};

struct strings {
  data::string short_s;
  data::string long_s;
  data::string empty_s;
};

// Wide strings: 1d45f71 wrote their characters without aligning them, so
// the corpus only holds a wide string whose characters are the first heap
// block (aligned either way). Since then they are aligned, which changes the
// bytes of buffers where they used to land on an odd offset; such buffers
// failed the alignment check on load before (test/cstring_serialize_test.cc).
struct wide {
  data::u16string u16;
};

// cista has no type hash for cstring, so it is kept apart.
struct cstrings {
  data::cstring cs_short;
  data::cstring cs_long;
  data::cstring cs_empty;
};

struct vectors {
  data::vector<std::int32_t> vi;
  data::vector<bool> vb;
  data::vector<data::string> vs;
  data::vector<data::vector<std::uint16_t>> vv;
  data::vector<double> vd;
  data::vector<std::int32_t> v_empty;
};

struct graph_node {
  std::int64_t id;
  data::vector<data::ptr<graph_node>> edges;
  data::string name;
};

struct graph {
  data::vector<data::unique_ptr<graph_node>> nodes;
  data::ptr<graph_node> root;
  data::ptr<graph_node> null_ptr;
};

struct indexed_graph {
  data::indexed_vector<std::int32_t> values;
  data::vector<data::ptr<std::int32_t>> refs;
};

struct maps {
  data::hash_map<data::string, std::int64_t> m;
  data::hash_set<std::uint32_t> s;
  data::hash_map<std::int64_t, data::string> ms;
  data::hash_map<std::int32_t, std::int32_t> m_empty;
};

struct misc {
  data::array<std::int32_t, 3> arr;
  data::array<inner, 2> arr_s;
  cista::optional<std::int32_t> oi;
  cista::optional<data::string> os;
  cista::optional<std::int32_t> on;
  data::variant<std::int32_t, data::string, inner> var;
  cista::tuple<std::int32_t, data::string, double> tup;
  cista::pair<std::int32_t, data::string> pr;
  cista::strong<std::int32_t, tag_a> st;
  std::chrono::seconds secs;
  std::chrono::time_point<std::chrono::system_clock, std::chrono::milliseconds>
      tp;
};

struct bits {
  cista::bitset<100> bs;
  data::bitvec bv;
};

struct multi {
  data::vecvec<std::uint32_t, char> vv;
  data::mutable_fws_multimap<std::uint32_t, std::int32_t> mm;
  data::nvec<std::uint32_t, std::int32_t, 2> nv;
};

struct members_t {
  auto cista_members() { return std::tie(a, s, v); }
  std::int32_t a;
  data::string s;
  data::vector<std::int32_t> v;
};

struct parent_t {
  auto cista_members() { return std::tie(x, y); }
  std::int32_t x;
  std::int32_t y;
};

struct derived_t : parent_t {
  auto cista_members() { return std::tie(*static_cast<parent_t*>(this), z); }
  std::int64_t z;
};

struct unique_tree {
  std::int32_t v;
  std::uint32_t filler;
  data::vector<data::unique_ptr<unique_tree>> children;
};

// Hash map entries are built from temporaries, so their padding bytes are
// not deterministic: the entry types here have no padding.
struct keyed {
  data::hash_map<derived_t, std::int64_t> m;
};

// ---- values -----------------------------------------------------------------
// Each fill() writes into a value-initialised object that lives in zeroed
// storage. Elements of heap containers are built in place.

inline void fill(empty&) {}

inline void fill(scalars& s) {
  s.i64 = -1234567890123LL;
  s.u64 = 0xF0E1D2C3B4A59687ULL;
  s.i32 = -7;
  s.u32 = 0xDEADBEEFU;
  s.i16 = -300;
  s.u16 = 0xBEEFU;
  s.i8 = -5;
  s.u8 = 250U;
  s.b = true;
  s.c = 'q';
}

inline void fill(floats& f) {
  f.d = 3.25;
  f.f = -0.5F;
  f.i = 42;
}

inline void fill(enums& e) {
  e.ue = ue_b;
  e.ne = tmpl_holder<int>::nested_e::q;
  e.i16 = -3;
  e.c = color::blue;
  e.filler = 0U;
}

inline void fill(inner& i, std::int32_t const k) {
  i.a = k;
  i.b = -k;
  i.s = k % 2 == 0 ? "short" : "a string that is longer than fifteen";
}

inline void fill(nested& n) {
  fill(n.i, 1);
  for (auto k = 2; k != 6; ++k) {
    fill(n.v.emplace_back(), k);
  }
  n.x = 77;
}

inline void fill(strings& s) {
  s.short_s = "short";
  s.long_s = "this one does not fit into the short buffer";
}

inline void fill(wide& w) { w.u16 = u"wide characters, long enough for the heap"; }

inline void fill(cstrings& s) {
  s.cs_short = "cs";
  s.cs_long = "a cstring that is long enough to need the heap";
}

inline void fill(vectors& v) {
  for (auto i = 0; i != 10; ++i) {
    v.vi.push_back(i * i - 20);
    v.vb.push_back(i % 3 == 0);
    v.vd.push_back(i / 4.0);
  }
  v.vs.emplace_back("one");
  v.vs.emplace_back("two hundred and twenty two thousand");
  v.vs.emplace_back("");
  for (auto i = 0U; i != 3U; ++i) {
    auto& inner_v = v.vv.emplace_back();
    for (auto j = 0U; j != i + 1U; ++j) {
      inner_v.push_back(static_cast<std::uint16_t>(i * 100U + j));
    }
  }
}

inline void fill(graph& g) {
  for (auto i = 0; i != 4; ++i) {
    auto& n = g.nodes.emplace_back(data::make_unique<graph_node>());
    n->id = i * 11;
    n->name = i % 2 == 0 ? "even" : "an odd node with a rather long name";
  }
  g.nodes[0]->edges.push_back(g.nodes[1].get());
  g.nodes[0]->edges.push_back(g.nodes[2].get());
  g.nodes[1]->edges.push_back(g.nodes[0].get());
  g.nodes[2]->edges.push_back(g.nodes[2].get());
  g.nodes[3]->edges.push_back(g.nodes[1].get());
  g.root = g.nodes[3].get();
  g.null_ptr = nullptr;
}

inline void fill(indexed_graph& g) {
  for (auto i = 0; i != 6; ++i) {
    g.values.push_back(i * 3);
  }
  g.refs.push_back(&g.values[4]);
  g.refs.push_back(&g.values[0]);
  g.refs.push_back(nullptr);
  g.refs.push_back(&g.values[5]);
}

inline void fill(maps& m) {
  m.m.emplace("one", 1);
  m.m.emplace("a key that is long enough for the heap", -2);
  m.m.emplace("three", 3);
  for (auto i = 0U; i != 20U; ++i) {
    m.s.emplace(i * 7U);
  }
  m.ms.emplace(1, "x");
  m.ms.emplace(2, "a value string that lives on the heap");
  zero_unused_slots(m.m);
  zero_unused_slots(m.s);
  zero_unused_slots(m.ms);
}

inline void fill(misc& m) {
  m.arr = {1, 2, 3};
  fill(m.arr_s[0], 10);
  fill(m.arr_s[1], 11);
  m.oi = 99;
  m.os = data::string{"an optional string that is quite long"};
  m.var = data::string{"variant holds a long string here"};
  cista::get<0>(m.tup) = 5;
  cista::get<1>(m.tup) = "tuple";
  cista::get<2>(m.tup) = 2.5;
  m.pr.first = 8;
  m.pr.second = "pair second, also long enough";
  m.st = cista::strong<std::int32_t, tag_a>{123};
  m.secs = std::chrono::seconds{3600};
  m.tp = std::chrono::time_point<std::chrono::system_clock,
                                 std::chrono::milliseconds>{
      std::chrono::milliseconds{1700000000123LL}};
}

inline void fill(bits& b) {
  for (auto i = 0U; i < 100U; i += 3U) {
    b.bs.set(i, true);
  }
  b.bv.resize(77U);
  for (auto i = 0U; i < 77U; i += 5U) {
    b.bv.set(i, true);
  }
}

inline void fill(multi& m) {
  m.vv.emplace_back("hello");
  m.vv.emplace_back("");
  m.vv.emplace_back("world!");
  m.mm[0].push_back(4);
  m.mm[0].push_back(5);
  m.mm[3].push_back(-1);
  m.nv.emplace_back(
      std::vector<std::vector<std::int32_t>>{{1, 2}, {}, {3, 4, 5}});
  m.nv.emplace_back(std::vector<std::vector<std::int32_t>>{{6}});
}

inline void fill(members_t& m) {
  m.a = 17;
  m.s = "members string long enough for heap";
  m.v.push_back(3);
  m.v.push_back(1);
}

inline void fill(derived_t& d) {
  d.x = 1;
  d.y = 2;
  d.z = 3;
}

inline void fill_tree(unique_tree& t, std::int32_t const depth,
                      std::int32_t& counter) {
  t.v = counter++;
  t.filler = 0U;
  if (depth == 0) {
    return;
  }
  for (auto i = 0; i != 2; ++i) {
    auto& c = t.children.emplace_back(data::make_unique<unique_tree>());
    fill_tree(*c, depth - 1, counter);
  }
}

inline void fill(unique_tree& t) {
  auto counter = std::int32_t{0};
  fill_tree(t, 3, counter);
}

inline void fill(keyed& k) {
  for (auto i = 0; i != 5; ++i) {
    auto key = derived_t{};
    key.x = i;
    key.y = i + 1;
    key.z = i * 1000;
    k.m.emplace(key, -i);
  }
  zero_unused_slots(k.m);
}

}  // namespace GOLDEN_NS
}  // namespace golden
