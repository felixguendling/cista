#include "doctest.h"

#ifdef SINGLE_HEADER
#include "cista.h"
#else
#include "cista/serialization.h"
#endif

namespace data = cista::raw;

TEST_CASE("pointer serialization") {
  struct serialize_me {
    data::unique_ptr<int> i_{data::make_unique<int>(77)};
    data::ptr<int> raw_{i_.get()};
  };

  cista::byte_buf buf;

  {
    serialize_me obj;
    buf = cista::serialize(obj);
  }  // EOL obj

  auto const deserialized = cista::deserialize<serialize_me>(buf);
  CHECK(deserialized->raw_ == deserialized->i_.get());
  CHECK(*deserialized->raw_ == 77);
  CHECK(*deserialized->i_.get() == 77);
}

// Two pointers refer to the value of the unique_ptr: `before_` is saved before
// the unique_ptr (the position of the value is not known yet), `after_` is
// saved after it. `dangling_` refers to a value that is not part of the
// serialized data, `null_` to nothing. `to_first_` refers to the value of
// `first_`, which is saved before any pointer.
template <template <typename> typename Ptr, typename UniquePtr,
          cista::mode Mode>
void check_pointers() {
  struct serialize_me {
    UniquePtr first_;
    Ptr<int> before_{nullptr};
    UniquePtr i_;
    Ptr<int> after_{nullptr};
    Ptr<int> dangling_{nullptr};
    Ptr<int> null_{nullptr};
    Ptr<int> to_first_{nullptr};
  };

  cista::byte_buf buf;

  {
    auto not_serialized = 78;
    serialize_me obj;
    obj.i_ = UniquePtr{new int{77}, true};
    obj.before_ = obj.i_.get();
    obj.after_ = obj.i_.get();
    obj.dangling_ = &not_serialized;
    obj.first_ = UniquePtr{new int{76}, true};
    obj.to_first_ = obj.first_.get();
    buf = cista::serialize<Mode>(obj);
  }  // EOL obj

  auto const deserialized = cista::deserialize<serialize_me, Mode>(buf);

  // Both pointers refer to the value in the loaded buffer.
  CHECK(*deserialized->i_.get() == 77);
  CHECK(deserialized->before_ == deserialized->i_.get());
  CHECK(deserialized->after_ == deserialized->i_.get());
  CHECK(*deserialized->first_.get() == 76);
  CHECK(deserialized->to_first_ == deserialized->first_.get());

  // There's nothing in the buffer the dangling pointer could refer to: it is
  // saved as nullptr (and not as an address of the program that saved it).
  CHECK(deserialized->dangling_ == nullptr);
  CHECK(deserialized->null_ == nullptr);
}

TEST_CASE("pointers to earlier, later and missing values") {
  using cista::mode;
  namespace raw = cista::raw;
  namespace offset = cista::offset;

  check_pointers<raw::ptr, raw::unique_ptr<int>, mode::NONE>();
  check_pointers<raw::ptr, raw::unique_ptr<int>,
                 mode::SERIALIZE_BIG_ENDIAN | mode::DEEP_CHECK>();
  check_pointers<offset::ptr, offset::unique_ptr<int>, mode::NONE>();
  check_pointers<offset::ptr, offset::unique_ptr<int>,
                 mode::SERIALIZE_BIG_ENDIAN | mode::DEEP_CHECK>();
}
