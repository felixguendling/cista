// Run-time benchmark.
//
// For every workload it prints one line per operation:
//   workload  operation  ns/op  instructions/op  bytes  fnv(bytes)
//
// - ns/op is the best of --runs runs (noisy, informational only).
// - instructions/op is counted with perf_event_open in user space (Linux).
//   It is stable enough to gate on. It is -1 when the counter is not
//   available, as in most virtual machines: count_instructions.py counts with
//   callgrind instead.
// - bytes and fnv identify the output. Every backend must print the same
//   values, so this also checks wire compatibility.
//
// Build: target cista-bench-runtime (CMake), once per backend.
// Usage: cista-bench-runtime [--runs N] [--scale S] [--filter substring]

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#if defined(__linux__)
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#if defined(__GLIBC__) || __has_include(<malloc.h>)
#include <malloc.h>
#endif

#if __has_include(<valgrind/callgrind.h>)
#include <valgrind/callgrind.h>
#define BENCH_HAS_CALLGRIND 1
#else
#define BENCH_HAS_CALLGRIND 0
#endif

#include "cista/containers/rtree.h"
#include "cista/serialization.h"

namespace bench {

namespace data = cista::offset;

// ---- instruction counter ---------------------------------------------------

struct instr_counter {
  instr_counter() {
#if defined(__linux__)
    perf_event_attr pe{};
    pe.type = PERF_TYPE_HARDWARE;
    pe.size = sizeof(pe);
    pe.config = PERF_COUNT_HW_INSTRUCTIONS;
    pe.disabled = 1;
    pe.exclude_kernel = 1;
    pe.exclude_hv = 1;
    fd_ = static_cast<int>(syscall(SYS_perf_event_open, &pe, 0, -1, -1, 0));
#endif
  }
  ~instr_counter() {
#if defined(__linux__)
    if (fd_ != -1) {
      close(fd_);
    }
#endif
  }
  instr_counter(instr_counter const&) = delete;
  instr_counter& operator=(instr_counter const&) = delete;

  bool ok() const { return fd_ != -1; }

  void start() {
#if BENCH_HAS_CALLGRIND
    CALLGRIND_TOGGLE_COLLECT;
#endif
#if defined(__linux__)
    if (fd_ != -1) {
      ioctl(fd_, PERF_EVENT_IOC_RESET, 0);
      ioctl(fd_, PERF_EVENT_IOC_ENABLE, 0);
    }
#endif
  }

  long long stop() {
#if BENCH_HAS_CALLGRIND
    CALLGRIND_TOGGLE_COLLECT;
#endif
#if defined(__linux__)
    if (fd_ != -1) {
      ioctl(fd_, PERF_EVENT_IOC_DISABLE, 0);
      long long count = 0;
      if (read(fd_, &count, sizeof(count)) == sizeof(count)) {
        return count;
      }
    }
#endif
    return -1;
  }

  // Under callgrind: writes what has been counted since the last call, for
  // count_instructions.py. Does nothing otherwise.
  static void dump(std::string const& workload, char const* operation,
                   std::size_t const n) {
#if BENCH_HAS_CALLGRIND
    auto const label = workload + ' ' + operation + ' ' + std::to_string(n);
    CALLGRIND_DUMP_STATS_AT(label.c_str());
#else
    (void)workload;
    (void)operation;
    (void)n;
#endif
  }

  int fd_{-1};
};

std::uint64_t fnv(std::vector<std::uint8_t> const& b) {
  auto h = std::uint64_t{14695981039346656037ULL};
  for (auto const c : b) {
    h = (h ^ c) * 1099511628211ULL;
  }
  return h;
}

template <typename T>
inline void do_not_optimize(T const& v) {
#if defined(__GNUC__)
  asm volatile("" : : "r,m"(v) : "memory");
#else
  static volatile auto sink = &v;
  (void)sink;
#endif
}

// ---- workloads
// ---------------------------------------------------------------

struct pod {
  std::uint64_t a;
  std::uint32_t b, c, d, e;
  std::uint16_t f, g;
  std::uint8_t h, i;
  float j;
};
static_assert(sizeof(pod) == 40U || sizeof(pod) == 32U);

struct inner {
  std::uint32_t x, y;
  double z;
};

// Workload types have no implicit padding, so that the output hash is the
// same in every build (padding bytes are not deterministic).
struct rec {
  std::uint64_t id;
  std::uint32_t kind;
  std::uint32_t flags;
  data::string name;
  data::vector<std::uint32_t> tags;
  double score;
  inner pos;
  data::array<inner, 2> box;
};

struct leaf {
  std::uint64_t a, b;
  std::uint32_t c, d;
};

struct msg {
  std::uint64_t id;
  std::uint32_t seq, flags;
  data::string text;
  inner pos;
};

struct strings_only {
  data::vector<data::string> v;
};

struct deep3 {
  std::uint32_t a;
  std::uint32_t filler;
  data::vector<std::uint16_t> b;
};
struct deep2 {
  deep3 x;
  data::vector<deep3> y;
};
struct deep1 {
  deep2 p;
  data::vector<deep2> q;
};

struct node {
  std::uint64_t id;
  data::vector<data::ptr<node>> out;
};
struct graph {
  data::vector<data::unique_ptr<node>> nodes;
};

using hmap = data::hash_map<std::uint64_t, inner>;
using hsmap = data::hash_map<data::string, std::uint64_t>;

using tree = data::rtree<std::uint64_t>;

// Older versions of Cista save what a deleted or moved entry has left behind.
// Without it, every version writes the same bytes.
void clear_unused_entries(tree& t) {
  auto used = std::vector<std::uint32_t>(t.nodes_.size(), 0U);
  auto todo = std::vector<tree::node_idx_t>{t.m_.root_};
  while (!todo.empty()) {
    auto const idx = todo.back();
    todo.pop_back();
    auto const& n = t.get_node(idx);
    used[cista::to_idx(idx)] = n.count_;
    if (n.kind_ == tree::kind::kBranch) {
      for (auto i = 0U; i != n.count_; ++i) {
        todo.push_back(n.children_[i]);
      }
    }
  }
  auto idx = std::size_t{0U};
  for (auto& n : t.nodes_) {
    for (auto i = std::size_t{used[idx]}; i != n.rects_.size(); ++i) {
      n.rects_[i] = tree::rect{};
      if (n.kind_ == tree::kind::kLeaf) {
        n.data_[i] = 0U;
      } else {
        n.children_[i] = tree::node_idx_t{0U};
      }
    }
    ++idx;
  }
}

struct workload {
  std::string name_;
  std::function<void()> build_;  // build input data (not measured)
  std::function<std::vector<std::uint8_t>()> save_;
  std::function<void(std::vector<std::uint8_t>&)> load_;
  bool small_;  // per-call cost: repeat many times
  // If save_ does not return the bytes: gets them (not measured).
  std::function<std::vector<std::uint8_t>()> read_back_{};
};

template <typename T, cista::mode Mode>
workload make_workload(std::string name, std::function<void(T&)> init,
                       bool const small) {
  auto value = std::make_shared<T>();
  auto out = std::make_shared<cista::buf<std::vector<std::uint8_t>>>();
  return workload{std::move(name),
                  [value, init]() {
                    *value = T{};
                    init(*value);
                  },
                  [value, out]() {
                    out->reset();
                    cista::serialize<Mode>(*out, *value);
                    return out->buf_;
                  },
                  [](std::vector<std::uint8_t>& b) {
                    auto const* const p = cista::deserialize<T, Mode>(b);
                    do_not_optimize(p);
                  },
                  small,
                  {}};
}

// Saves to a file. Loading is not measured: it does not depend on the target.
template <typename T, cista::mode Mode>
workload make_file_workload(std::string name, std::function<void(T&)> init) {
  constexpr auto const path = "cista-bench-runtime.bin";
  auto value = std::make_shared<T>();
  return workload{std::move(name),
                  [value, init]() {
                    *value = T{};
                    init(*value);
                  },
                  [value]() {
                    auto f = cista::file{path, "w+"};
                    cista::serialize<Mode>(f, *value);
                    return std::vector<std::uint8_t>{};
                  },
                  {},
                  false,
                  []() {
                    auto const b = cista::file{path, "r"}.content();
                    std::remove(path);
                    return std::vector<std::uint8_t>(b.begin(), b.end());
                  }};
}

std::vector<workload> workloads(std::size_t const scale) {
  using cista::mode;
  auto w = std::vector<workload>{};

  auto const pods = [scale](data::vector<pod>& v) {
    v.resize(static_cast<std::uint32_t>(2'000'000U * scale / 10U));
    auto i = std::uint32_t{0U};
    for (auto& p : v) {
      std::memset(&p, 0, sizeof(p));
      p.a = i * 7ULL;
      p.b = i;
      p.c = i ^ 0x55U;
      p.d = i * 3U;
      p.e = 1U;
      p.f = static_cast<std::uint16_t>(i);
      p.g = 2U;
      p.h = static_cast<std::uint8_t>(i);
      p.i = 3U;
      p.j = static_cast<float>(i) * 0.5F;
      ++i;
    }
  };
  w.push_back(
      make_workload<data::vector<pod>, mode::NONE>("pods", pods, false));
  w.push_back(make_workload<data::vector<pod>, mode::SERIALIZE_BIG_ENDIAN>(
      "pods-big-endian", pods, false));

  auto const recs = [scale](data::vector<rec>& v) {
    auto const n = 300'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      auto& r = v.emplace_back();
      r.id = i;
      r.kind = i % 7U;
      r.name = i % 2U == 0U ? "short" : "a record name that is too long";
      for (auto j = 0U; j != 8U; ++j) {
        r.tags.push_back(i + j);
      }
      r.score = i * 0.25;
      r.pos = inner{i, i + 1U, 1.5};
      r.box[0] = inner{1U, 2U, 3.0};
      r.box[1] = inner{4U, 5U, 6.0};
    }
  };
  w.push_back(
      make_workload<data::vector<rec>, mode::NONE>("recs", recs, false));

  auto const forest = [scale](data::vector<data::unique_ptr<leaf>>& v) {
    auto const n = 500'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      v.emplace_back(data::make_unique<leaf>(leaf{i, i * 2ULL, i, 7U}));
    }
  };
  w.push_back(make_workload<data::vector<data::unique_ptr<leaf>>, mode::NONE>(
      "forest", forest, false));
  w.push_back(
      make_workload<data::vector<data::unique_ptr<leaf>>, mode::DEEP_CHECK>(
          "forest-deep-check", forest, false));

  auto const m = [](msg& x) {
    x.id = 1234567U;
    x.seq = 42U;
    x.flags = 3U;
    x.text = "thirty characters long message";
    x.pos = inner{7U, 8U, 9.5};
  };
  w.push_back(make_workload<msg, mode::NONE>("msg", m, true));
  w.push_back(make_workload<msg, mode::WITH_VERSION>("msg-version", m, true));
  w.push_back(make_workload<msg, mode::WITH_VERSION | mode::WITH_INTEGRITY>(
      "msg-version-integrity", m, true));
  w.push_back(make_workload<msg, mode::WITH_STATIC_VERSION>(
      "msg-static-version", m, true));

  auto const strs = [scale](strings_only& s) {
    auto const n = 300'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      s.v.emplace_back(i % 3U == 0U ? "abc" : "a string that does not fit SSO");
    }
  };
  w.push_back(make_workload<strings_only, mode::NONE>("strings", strs, false));

  auto const deep = [scale](deep1& d) {
    auto const n = 20'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      auto& d2 = d.q.emplace_back();
      d2.x.a = i;
      d2.x.b.push_back(1U);
      for (auto j = 0U; j != 4U; ++j) {
        auto& d3 = d2.y.emplace_back();
        d3.a = j;
        d3.b.push_back(static_cast<std::uint16_t>(j));
        d3.b.push_back(static_cast<std::uint16_t>(i));
      }
    }
  };
  w.push_back(make_workload<deep1, mode::NONE>("deep-nesting", deep, false));

  auto const gr = [scale](graph& g) {
    auto const n = 100'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      auto& nd = g.nodes.emplace_back(data::make_unique<node>());
      nd->id = i;
    }
    for (auto i = 0U; i != n; ++i) {
      g.nodes[i]->out.push_back(g.nodes[(i * 7U + 1U) % n].get());
      g.nodes[i]->out.push_back(g.nodes[(i * 13U + 5U) % n].get());
    }
  };
  w.push_back(make_workload<graph, mode::NONE>("raw-pointers", gr, false));

  auto const hm = [scale](hmap& h) {
    auto const n = 200'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      h.emplace(i * 2654435761ULL, inner{i, i + 1U, 0.5});
    }
  };
  w.push_back(make_workload<hmap, mode::NONE>("hash-map", hm, false));

  auto const hsm = [scale](hsmap& h) {
    auto const n = 100'000U * scale / 10U;
    for (auto i = 0U; i != n; ++i) {
      h.emplace(data::string{"key-number-" + std::to_string(i)}, i);
    }
  };
  w.push_back(make_workload<hsmap, mode::NONE>("hash-map-strings", hsm, false));

  auto const indexed_pods = [scale](data::vector<cista::indexed<pod>>& v) {
    v.resize(static_cast<std::uint32_t>(500'000U * scale / 10U));
    auto i = std::uint32_t{0U};
    for (auto& p : v) {
      std::memset(static_cast<void*>(&p), 0, sizeof(p));
      p.a = i++;
    }
  };
  w.push_back(make_workload<data::vector<cista::indexed<pod>>, mode::NONE>(
      "indexed-pods", indexed_pods, false));

  auto const ints = [scale](data::vector<std::uint32_t>& v) {
    v.resize(static_cast<std::uint32_t>(5'000'000U * scale / 10U));
    auto i = std::uint32_t{0U};
    for (auto& x : v) {
      x = ++i;
    }
  };
  w.push_back(
      make_workload<data::vector<std::uint32_t>, mode::SERIALIZE_BIG_ENDIAN>(
          "ints-big-endian", ints, false));

  auto const wide = [scale](data::vector<data::u16string>& v) {
    for (auto i = 0U; i != 100'000U * scale / 10U; ++i) {
      v.emplace_back(u"a wide string of about forty characters.");
    }
  };
  w.push_back(make_workload<data::vector<data::u16string>, mode::NONE>(
      "wide-strings", wide, false));

  // A third of the entries is deleted again.
  auto const entries = [scale](std::uint32_t const full_size) {
    return [scale, full_size](tree& t) {
      auto const n = static_cast<std::uint32_t>(full_size * scale / 10U);
      auto const corner = [](std::uint32_t const i) {
        auto const x = i * 2654435761U;
        return tree::coord_t{static_cast<float>(x >> 20U),
                             static_cast<float>((x >> 8U) & 0xFFFU)};
      };
      for (auto i = 0U; i != n; ++i) {
        t.insert(corner(i), corner(i), std::uint64_t{i});
      }
      for (auto i = 0U; i < n; i += 3U) {
        t.delete_element(corner(i), corner(i), std::uint64_t{i});
      }
      clear_unused_entries(t);
    };
  };
  w.push_back(
      make_workload<tree, mode::NONE>("rtree", entries(500'000U), false));
  w.push_back(
      make_file_workload<tree, mode::NONE>("rtree-file", entries(50'000U)));

  return w;
}

}  // namespace bench

int main(int argc, char** argv) {
  auto runs = 3U;
  auto scale = std::size_t{10U};
  auto filter = std::string{};
  for (auto i = 1; i < argc; ++i) {
    auto const arg = std::string{argv[i]};
    if (arg == "--runs" && i + 1 < argc) {
      runs = static_cast<unsigned>(std::stoul(argv[++i]));
    } else if (arg == "--scale" && i + 1 < argc) {
      scale = std::stoul(argv[++i]);
    } else if (arg == "--filter" && i + 1 < argc) {
      filter = argv[++i];
    } else {
      std::fprintf(stderr,
                   "usage: %s [--runs N] [--scale S (10 = full)] "
                   "[--filter substring]\n",
                   argv[0]);
      return 1;
    }
  }

  auto counter = bench::instr_counter{};
#if defined(CISTA_BACKEND)
  std::printf("# backend: %s\n",
              CISTA_BACKEND == CISTA_BACKEND_REFLECTION ? "reflection"
              : CISTA_BACKEND == CISTA_BACKEND_PACKS    ? "packs"
                                                        : "legacy");
#else
  std::printf("# backend: legacy (pre-backend.h)\n");
#endif
  if (!counter.ok()) {
    std::printf("# instruction counter not available\n");
  }
  std::printf("# workload operation ns/op instructions/op bytes fnv\n");

  for (auto& w : bench::workloads(scale)) {
    if (!filter.empty() && w.name_.find(filter) == std::string::npos) {
      continue;
    }
#if defined(M_PERTURB)
    // Zero every allocation while the input is built, so that padding bytes
    // and with them the output hash are the same in every build.
    mallopt(M_PERTURB, 0xFF);
#endif
    w.build_();
#if defined(M_PERTURB)
    mallopt(M_PERTURB, 0);
#endif
    auto const reps = w.small_ ? 100'000U : 1U;

    // Save.
    auto out = w.save_();
    auto best_save = std::numeric_limits<double>::max();
    auto save_instr = -1LL;
    for (auto r = 0U; r != runs; ++r) {
      counter.start();
      auto const t0 = std::chrono::steady_clock::now();
      for (auto k = 0U; k != reps; ++k) {
        out = w.save_();
      }
      auto const t1 = std::chrono::steady_clock::now();
      auto const instr = counter.stop();
      best_save = std::min(
          best_save,
          std::chrono::duration<double, std::nano>(t1 - t0).count() / reps);
      save_instr = instr < 0 ? -1 : instr / static_cast<long long>(reps);
    }
    counter.dump(w.name_, "save", std::size_t{runs} * reps);

    if (w.read_back_) {
      out = w.read_back_();
    }
    std::printf("%s save %.1f %lld %zu %016llx\n", w.name_.c_str(), best_save,
                save_instr, out.size(),
                static_cast<unsigned long long>(bench::fnv(out)));
    std::fflush(stdout);
    if (!w.load_) {
      continue;
    }

    // Load: every run deserializes a fresh copy (loading converts in place).
    auto best_load = std::numeric_limits<double>::max();
    auto load_instr = -1LL;
    auto copies =
        std::vector<std::vector<std::uint8_t>>(reps == 1U ? 1U : 64U, out);
    for (auto r = 0U; r != runs; ++r) {
      for (auto& c : copies) {
        c = out;
      }
      auto elapsed = 0.0;
      auto instr_sum = 0LL;
      for (auto k = 0U; k != reps; ++k) {
        auto& c = copies[k % copies.size()];
        if (reps != 1U && k % copies.size() == 0U && k != 0U) {
          for (auto& cc : copies) {
            cc = out;
          }
        }
        counter.start();
        auto const t0 = std::chrono::steady_clock::now();
        w.load_(c);
        auto const t1 = std::chrono::steady_clock::now();
        auto const instr = counter.stop();
        instr_sum = instr < 0 || instr_sum < 0 ? -1 : instr_sum + instr;
        elapsed += std::chrono::duration<double, std::nano>(t1 - t0).count();
      }
      best_load = std::min(best_load, elapsed / reps);
      load_instr =
          instr_sum < 0 ? -1 : instr_sum / static_cast<long long>(reps);
    }
    counter.dump(w.name_, "load", std::size_t{runs} * reps);

    std::printf("%s load %.1f %lld %zu %016llx\n", w.name_.c_str(), best_load,
                load_instr, out.size(),
                static_cast<unsigned long long>(bench::fnv(out)));
    std::fflush(stdout);
  }
}
