// Runs a libFuzzer target without libFuzzer (the reflection
// engine needs GCC, and libFuzzer needs Clang).
//
//   replay <file>...                  run each input once
//   replay --mutate N --seed S <file>  also run N deterministic mutations of
//                                      every input (byte flips, truncation,
//                                      duplication)
//
// Build the fuzz source without MAIN and GENERATE_SEED, together with this
// file (CMake: cista-fuzz-<name>-replay, GCC only). Combine with
// -fsanitize=address,undefined to catch memory errors.

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(std::uint8_t const* data,
                                      std::size_t size);

namespace {

struct rng {
  std::uint64_t next() {
    s_ ^= s_ << 13U;
    s_ ^= s_ >> 7U;
    s_ ^= s_ << 17U;
    return s_;
  }
  std::uint64_t s_;
};

std::vector<std::uint8_t> mutate(std::vector<std::uint8_t> v, rng& r) {
  if (v.empty()) {
    v.push_back(static_cast<std::uint8_t>(r.next()));
    return v;
  }
  switch (r.next() % 4U) {
    case 0:  // flip one byte
      v[r.next() % v.size()] ^= static_cast<std::uint8_t>(1U + r.next() % 255U);
      break;
    case 1: {  // overwrite up to eight bytes
      auto const n = 1U + r.next() % 8U;
      for (auto i = 0U; i != n; ++i) {
        v[r.next() % v.size()] = static_cast<std::uint8_t>(r.next());
      }
      break;
    }
    case 2:  // truncate
      v.resize(r.next() % v.size());
      break;
    default: {  // duplicate a range
      auto const from = r.next() % v.size();
      auto const n = 1U + r.next() % (v.size() - from);
      auto const copy =
          std::vector<std::uint8_t>(v.begin() + static_cast<long>(from),
                                    v.begin() + static_cast<long>(from + n));
      v.insert(v.end(), copy.begin(), copy.end());
    }
  }
  return v;
}

}  // namespace

int main(int argc, char** argv) {
  auto mutations = 0UL;
  auto seed = std::uint64_t{0x9E3779B97F4A7C15ULL};
  auto files = std::vector<std::string>{};
  for (auto i = 1; i < argc; ++i) {
    auto const arg = std::string{argv[i]};
    if (arg == "--mutate" && i + 1 < argc) {
      mutations = std::stoul(argv[++i]);
    } else if (arg == "--seed" && i + 1 < argc) {
      seed = std::stoull(argv[++i]);
    } else {
      files.push_back(arg);
    }
  }

  auto runs = 0UL;
  for (auto const& f : files) {
    std::ifstream in{f, std::ios::binary};
    if (!in) {
      std::fprintf(stderr, "cannot open %s\n", f.c_str());
      return 1;
    }
    auto input = std::vector<std::uint8_t>{std::istreambuf_iterator<char>{in},
                                           std::istreambuf_iterator<char>{}};
    if (input.empty()) {  // targets without a seed: start from noise
      auto r = rng{seed};
      input.resize(256U);
      for (auto& b : input) {
        b = static_cast<std::uint8_t>(r.next());
      }
    }
    LLVMFuzzerTestOneInput(input.data(), input.size());
    ++runs;
    auto r = rng{seed ^ input.size()};
    for (auto m = 0UL; m != mutations; ++m) {
      auto const v = mutate(input, r);
      LLVMFuzzerTestOneInput(v.data(), v.size());
      ++runs;
    }
  }
  std::printf("%lu inputs run\n", runs);
  return 0;
}
