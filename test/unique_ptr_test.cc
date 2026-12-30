#include "doctest.h"

#include <any>
#include <utility>
#include <vector>

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/containers/unique_ptr.h"
#endif

struct list_node {
  cista::raw::unique_ptr<list_node> next_;
  int id_{0};
};

// 1 -> 2 -> 3: the assigned pointer is owned by the node that the assignment
// deletes. It has to be taken over before.
TEST_CASE("unique_ptr remove the first list node") {
  auto head = cista::raw::unique_ptr<list_node>{};
  for (auto const id : {3, 2, 1}) {
    auto node = cista::raw::make_unique<list_node>();
    node->id_ = id;
    node->next_ = std::move(head);
    head = std::move(node);
  }
  REQUIRE(head->id_ == 1);

  head = std::move(head->next_);
  CHECK(head->id_ == 2);
  head = std::move(head->next_);
  CHECK(head->id_ == 3);
  head = std::move(head->next_);
  CHECK(head == nullptr);
}

// Moving a pointer to itself keeps the object.
TEST_CASE("unique_ptr self move assignment") {
  auto p = cista::offset::make_unique<int>(3);
  auto& same = p;
  p = std::move(same);
  REQUIRE(p != nullptr);
  CHECK(*p == 3);
}

// A pointer that doesn't own its object (e.g. in a deserialized buffer) is null
// after a reset, too. The object itself is not deleted.
TEST_CASE("unique_ptr reset without ownership") {
  auto x = 7;

  auto p = cista::raw::unique_ptr<int>{&x, false};
  p.reset();
  CHECK(p == nullptr);

  auto q = cista::raw::unique_ptr<int>{&x, false};
  q = nullptr;
  CHECK(q == nullptr);

  CHECK(x == 7);
}

// std::any can hold a vector. So braces would create a vector with one entry
// (the original vector) instead of a copy.
TEST_CASE("make_unique copies a vector of any") {
  auto const v = std::vector<std::any>{1, 2, 3};
  CHECK(cista::raw::make_unique<std::vector<std::any>>(v)->size() == 3U);
  CHECK(cista::offset::make_unique<std::vector<std::any>>(v)->size() == 3U);
}
