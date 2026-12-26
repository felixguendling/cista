// Links a translation unit built with the reflection engine and one built
// without it (CISTA_NO_REFLECTION: binding packs). Both must write the same
// bytes and read each other's buffers.
#include <cstdio>

#include "shared.h"

int main() {
  auto const a = mixed::serialize_reflection();
  auto const b = mixed::serialize_fallback();
  auto ok = a == b;
  ok = mixed::load_reflection(b) && ok;
  ok = mixed::load_fallback(a) && ok;
  std::printf("%s\n", ok ? "mixed backends: OK" : "mixed backends: FAILED");
  return ok ? 0 : 1;
}
