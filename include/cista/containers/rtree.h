#pragma once

#include <cinttypes>
#include <cstring>
#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <vector>

#include "cista/cista_member_offset.h"
#include "cista/containers/array.h"
#include "cista/containers/mmap_vec.h"
#include "cista/containers/vector.h"
#include "cista/endian/conversion.h"
#include "cista/engine/byte_range.h"
#include "cista/engine/overload_tags.h"
#include "cista/io.h"
#include "cista/mode.h"
#include "cista/offset_t.h"

namespace cista {

template <typename Ctx, typename T>
detail::generic_tag<T> serialize(Ctx& c, T const* origin, offset_t const pos);

namespace detail {

// Defined in cista/serialization.h.
template <std::size_t Block, typename Ctx>
void write_zero_blocks(Ctx& c, offset_t pos, std::size_t n);

template <typename Ctx, typename T>
void serialize_elements(Ctx& c, T const* el, std::size_t size, offset_t pos);

template <typename T, typename Ctx>
void serialize_empty_elements(Ctx& c, std::size_t size, offset_t pos);

template <typename Ctx, std::size_t N>
void zero_gaps(Ctx& c, offset_t pos, std::size_t size,
               std::array<byte_range, N> ranges);

template <typename Ctx, typename T>
void deserialize_elements(Ctx const& c, T* el, std::size_t n);

}  // namespace detail

template <typename DataType,  //
          template <typename, typename...> typename VectorType,  //
          std::uint32_t Dims,  //
          typename NumType,  //
          std::uint32_t MaxItems,  //
          typename SizeType>
struct basic_rtree {
  static constexpr auto const kInfinity = std::numeric_limits<NumType>::max();

  static constexpr auto const kSplitMinItemsPercentage = 10U;
  static constexpr auto const kSplitMinItems =
      ((MaxItems * kSplitMinItemsPercentage) / 100) + 1;

  enum class kind : std::uint8_t { kLeaf, kBranch, kEndFreeList };

  struct node;

  using node_idx_t = strong<SizeType, struct node_idx_>;
  using vector_t = VectorType<node_idx_t, node>;
  using coord_t = array<NumType, Dims>;

  struct rect {
    static inline bool feq(NumType a, NumType b) { return !(a < b || a > b); }

    NumType united_area(rect const& other_rect) const noexcept {
      auto result = NumType{1};
      for (auto i = 0U; i != Dims; ++i) {
        result *= (std::max(max_[i], other_rect.max_[i]) -
                   std::min(min_[i], other_rect.min_[i]));
      }
      return result;
    }

    NumType area() const noexcept {
      auto result = NumType{1};
      for (auto i = 0U; i != Dims; i++) {
        result *= (max_[i] - min_[i]);
      }
      return result;
    }

    bool contains(rect const& other_rect) const noexcept {
      auto bits = 0U;
      for (auto i = 0U; i != Dims; i++) {
        bits |= (other_rect.min_[i] < min_[i]);
        bits |= (other_rect.max_[i] > max_[i]);
      }
      return bits == 0;
    }

    bool intersects(rect const& other_rect) const noexcept {
      auto bits = 0;
      for (auto i = 0U; i != Dims; i++) {
        bits |= other_rect.min_[i] > max_[i];
        bits |= other_rect.max_[i] < min_[i];
      }
      return bits == 0;
    }

    bool onedge(rect const& other_rect) noexcept {
      for (auto i = 0U; i < Dims; i++) {
        if (feq(min_[i], other_rect.min_[i]) ||
            feq(max_[i], other_rect.max_[i])) {
          return true;
        }
      }
      return false;
    }

    void expand(rect const& new_rect) noexcept {
      for (auto i = 0U; i < Dims; i++) {
        min_[i] = std::min(min_[i], new_rect.min_[i]);
        max_[i] = std::max(max_[i], new_rect.max_[i]);
      }
    }

    std::uint32_t largest_axis() const noexcept {
      auto axis = 0U;
      auto nlength = max_[0] - min_[0];
      for (std::uint32_t i = 1; i != Dims; ++i) {
        auto const length = max_[i] - min_[i];
        if (length > nlength) {
          nlength = length;
          axis = i;
        }
      }
      return axis;
    }

    bool equals(rect const& other_rect) {
      if (!coord_t_equal(min_, other_rect.min_) ||
          !coord_t_equal(max_, other_rect.max_)) {
        return false;
      }
      return true;
    }

    bool coord_t_equal(coord_t const& coord_1, coord_t const& coord_2) const {
      for (size_t i = 0; i < Dims; ++i) {
        if (!feq(coord_1[i], coord_2[i])) {
          return false;
        }
      }
      return true;
    }

    coord_t min_{0}, max_{0};
  };

  struct node {
    void sort_by_axis(std::uint32_t const axis, bool const rev,
                      bool const max) {
      auto const by_index =
          max ? static_cast<std::uint32_t>(Dims + axis) : axis;
      qsort(0U, count_, by_index, rev);
    }

    /// Quicksort implementation for sorting rectangles and their attached data.
    void qsort(std::uint32_t const start, std::uint32_t const end,
               std::uint32_t const index, bool const rev) {
      // Simplification for the struct rect
      struct rect4 {
        NumType all[Dims * 2U];
      };

      auto const nrects = end - start;
      if (nrects < 2) {
        return;
      }
      auto left = 0U;
      auto const right = nrects - 1;
      auto const pivot = nrects / 2;
      swap(start + pivot, start + right);
      auto const rects = reinterpret_cast<rect4 const*>(&rects_[start]);
      if (!rev) {
        for (auto i = 0U; i != nrects; ++i) {
          if (rects[i].all[index] < rects[right].all[index]) {
            swap(start + i, start + left);
            ++left;
          }
        }
      } else {
        for (auto i = 0U; i != nrects; ++i) {
          if (rects[right].all[index] < rects[i].all[index]) {
            swap(start + i, start + left);
            ++left;
          }
        }
      }
      swap(start + left, start + right);
      qsort(start, start + left, index, rev);
      qsort(start + left + 1, end, index, rev);
    }

    std::uint32_t choose_least_enlargement(rect const& insert_rect) const {
      auto j = 0U;
      auto j_enlarge = kInfinity;
      for (auto i = 0U; i < count_; i++) {
        // calculate the enlarged area
        auto const uarea = rects_[i].united_area(insert_rect);
        auto const area = rects_[i].area();
        auto const enlarge = uarea - area;
        if (enlarge < j_enlarge) {
          j = i;
          j_enlarge = static_cast<NumType>(enlarge);
        }
      }
      return j;
    }

    /// Moves a rectangle and it's data from this node to into
    void move_rect_at_index_into(std::uint32_t const index,
                                 node& into) noexcept {
      into.rects_[into.count_] = rects_[index];
      rects_[index] = rects_[count_ - 1];
      if (kind_ == kind::kLeaf) {
        into.data_[into.count_] = data_[index];
        data_[index] = data_[count_ - 1];
      } else {
        into.children_[into.count_] = children_[index];
        children_[index] = children_[count_ - 1U];
      }
      --count_;
      ++into.count_;
    }

    /// Swaps rectangles and their data.
    void swap(std::uint32_t const i, std::uint32_t const j) noexcept {
      std::swap(rects_[i], rects_[j]);
      if (kind_ == kind::kLeaf) {
        std::swap(data_[i], data_[j]);
      } else {
        std::swap(children_[i], children_[j]);
      }
    }

    rect bounding_box() const noexcept {
      assert(count_ <= MaxItems);
      auto temp_rect = rects_[0U];
      for (auto i = 1U; i < count_; ++i) {
        temp_rect.expand(rects_[i]);
      }
      return temp_rect;
    }

    // The vector has copied all nodes as they are. What is written here are the
    // differences, in as few writes as possible.
    template <typename Ctx>
    friend void serialize(Ctx& c, node const* origin,
                          cista::offset_t const pos) {
      using Type = std::decay_t<decltype(*origin)>;
      constexpr auto const converts = endian_conversion_necessary<Ctx::MODE>();
      auto const is_leaf = origin->kind_ == kind::kLeaf;
      auto const rects = pos + cista_member_offset(Type, rects_);
      auto const entries = pos + cista_member_offset(Type, children_);

      // Only the first count_ entries of a node carry data. The others can
      // still hold what has been deleted: they are written like those of a new
      // node. (A node of the free list keeps the link to the next one in
      // count_. Apart from the last one it cannot be told from a node in use,
      // but add_to_free_list has cleared its entries.)
      auto const used = static_cast<std::size_t>(
          origin->kind_ == kind::kEndFreeList ? 0U : origin->n_entries());

      if constexpr (converts) {
        c.write(pos + cista_member_offset(Type, count_),
                convert_endian<Ctx::MODE>(origin->count_));
        detail::serialize_elements(c, origin->rects_.data(), used, rects);
        if (!is_leaf) {
          detail::serialize_elements(c, origin->children_.data(), used,
                                     entries);
        }
      }

      detail::write_zero_blocks<512U>(
          c, rects + static_cast<offset_t>(used * sizeof(rect)),
          (MaxItems - used) * sizeof(rect));

      // The entries are the last member. With ZERO_PADDING, everything behind
      // those in use is 0, up to the end of the node.
      auto const used_bytes =
          used * (is_leaf ? sizeof(DataType) : sizeof(node_idx_t));
      auto const all_bytes =
          is_mode_enabled(Ctx::MODE, mode::ZERO_PADDING)
              ? sizeof(Type) - static_cast<std::size_t>(
                                   cista_member_offset(Type, children_))
              : (is_leaf ? sizeof(data_vector_t) : sizeof(node_vector_t));
      detail::write_zero_blocks<512U>(
          c, entries + static_cast<offset_t>(used_bytes),
          all_bytes - used_bytes);

      if constexpr (is_mode_enabled(Ctx::MODE, mode::ZERO_PADDING)) {
        constexpr auto const range = [](offset_t const off,
                                        std::size_t const size) {
          return detail::byte_range{static_cast<std::size_t>(off), size};
        };
        auto const first = cista_member_offset(Type, children_);
        detail::zero_gaps(
            c, pos, sizeof(Type),
            std::array{
                range(cista_member_offset(Type, count_),
                      sizeof(origin->count_)),
                range(cista_member_offset(Type, kind_), sizeof(origin->kind_)),
                range(cista_member_offset(Type, rects_),
                      sizeof(origin->rects_)),
                range(first, sizeof(Type) - static_cast<std::size_t>(first))});
      }

      constexpr auto const is_verbatim_integer =
          std::is_integral_v<DataType> && !std::is_same_v<DataType, bool> &&
          (sizeof(DataType) == 1U || !converts);
      if constexpr (!is_verbatim_integer) {
        if (is_leaf) {
          detail::serialize_elements(c, origin->data_.data(), used, entries);
          if constexpr (is_mode_disabled(Ctx::MODE, mode::ZERO_PADDING)) {
            // Loading only visits the entries in use. The others are written
            // like empty ones, not as they are: in a loaded tree, a pointer in
            // one of them is still an offset.
            detail::serialize_empty_elements<DataType>(
                c, MaxItems - used,
                entries + static_cast<offset_t>(used_bytes));
          }
        }
      }
    }

    template <typename Ctx>
    friend void deserialize(Ctx const& c, node* el) {
      c.check_ptr(el);
      if constexpr (endian_conversion_necessary<Ctx::MODE>() &&
                    is_mode_disabled(Ctx::MODE, mode::_PHASE_II)) {
        c.convert_endian(el->count_);
        deserialize(c, &el->rects_);
        if (el->kind_ != kind::kLeaf) {
          for (auto i = 0U; i != el->n_entries(); ++i) {
            c.convert_endian(el->children_[i].v_);
          }
        }
      }
      // Everything else depends on where the node is used: see
      // cista_is_consistent.
      c.require(el->kind_ <= kind::kEndFreeList, "rtree node kind");
      if (el->kind_ == kind::kLeaf) {
        detail::deserialize_elements(c, el->data_.data(), el->n_entries());
      }
    }

    template <typename Ctx, typename Fn>
    friend void recurse(Ctx&, node* el, Fn&& fn) {
      if (el->kind_ == kind::kLeaf) {
        auto const n = el->n_entries();
        for (auto i = 0U; i != n; ++i) {
          fn(&el->data_[i]);
        }
      }
    }

    // The number of entries that may be read. A node of the free list keeps its
    // kind, but has the index of the next one in count_: any number.
    std::uint32_t n_entries() const noexcept {
      return count_ <= MaxItems ? count_ : 0U;
    }

    using node_vector_t = array<node_idx_t, MaxItems>;
    using data_vector_t = array<DataType, MaxItems>;

    std::uint32_t count_{0U};
    kind kind_;
    array<rect, MaxItems> rects_;

    union {
      node_vector_t children_;
      data_vector_t data_;
    };
  };

  void insert(coord_t const& min, coord_t const& max, DataType const& data) {
    auto const insert_rect = rect{min, max};
    while (true) {
      if (m_.root_ == node_idx_t::invalid()) {
        m_.root_ = node_new(kind::kLeaf);
        m_.rect_ = insert_rect;
        m_.height_ = 1U;
      }

      auto split = false;
      node_insert(m_.rect_, m_.root_, insert_rect, std::move(data), 0, split);
      if (!split) {
        m_.rect_.expand(insert_rect);
        ++m_.count_;
        return;
      }

      auto new_root_idx = node_new(kind::kBranch);

      auto right = node_idx_t::invalid();

      node_split(m_.rect_, m_.root_, right);

      auto& new_root = get_node(new_root_idx);
      new_root.rects_[0] = get_node(m_.root_).bounding_box();
      new_root.rects_[1] = get_node(right).bounding_box();
      new_root.children_[0] = m_.root_;
      new_root.children_[1] = right;
      m_.root_ = new_root_idx;
      new_root.count_ = 2;
      ++m_.height_;
    }
  }

  void node_insert(rect const& nr, node_idx_t const n_idx,
                   rect const& insert_rect, DataType data, std::uint32_t depth,
                   bool& split) {
    auto& current_node = get_node(n_idx);
    if (current_node.kind_ == kind::kLeaf) {
      if (current_node.count_ == MaxItems) {
        split = true;
        return;
      }

      auto const index = static_cast<std::uint32_t>(current_node.count_);
      current_node.rects_[index] = insert_rect;
      current_node.data_[index] = std::move(data);
      current_node.count_++;
      split = false;
      return;
    }

    // Choose a subtree for inserting the rectangle.
    auto const i = node_choose(current_node, insert_rect, depth);
    node_insert(current_node.rects_[i], current_node.children_[i], insert_rect,
                data, depth + 1U, split);
    if (!split) {
      get_node(n_idx).rects_[i].expand(insert_rect);
      return;
    }

    // split the child node
    if (get_node(n_idx).count_ == MaxItems) {
      split = true;
      return;
    }
    node_idx_t right;
    node_split(get_node(n_idx).rects_[i], get_node(n_idx).children_[i], right);

    // n1 should be replaceable with current_node
    auto& n1 = get_node(n_idx);
    n1.rects_[i] = get_node(n1.children_[i]).bounding_box();
    n1.rects_[n1.count_] = get_node(right).bounding_box();
    n1.children_[n1.count_] = right;
    n1.count_++;
    node_insert(nr, n_idx, insert_rect, std::move(data), depth, split);
  }

  void node_split(rect node_rect, node_idx_t const n_idx,
                  node_idx_t& right_out) {
    auto const axis = node_rect.largest_axis();
    right_out = node_new(get_node(n_idx).kind_);
    auto& old_node = get_node(n_idx);
    auto& right = get_node(right_out);
    for (auto i = 0U; i < old_node.count_; ++i) {
      auto const min_dist =
          old_node.rects_[i].min_[axis] - node_rect.min_[axis];
      auto const max_dist =
          node_rect.max_[axis] - old_node.rects_[i].max_[axis];
      if (max_dist < min_dist) {
        // move to right
        old_node.move_rect_at_index_into(i, right);
        --i;
      }
    }

    // MINITEMS by moving datas into underflowed nodes.
    if (old_node.count_ < kSplitMinItems) {
      // reverse sort by min axis
      right.sort_by_axis(axis, true, false);
      do {
        right.move_rect_at_index_into(right.count_ - 1, old_node);
      } while (old_node.count_ < kSplitMinItems);
    } else if (right.count_ < kSplitMinItems) {
      // reverse sort by max axis
      old_node.sort_by_axis(axis, true, true);
      do {
        old_node.move_rect_at_index_into(old_node.count_ - 1, right);
      } while (right.count_ < kSplitMinItems);
    }
    if (old_node.kind_ == kind::kBranch) {
      old_node.sort_by_axis(0, true, false);
      right.sort_by_axis(0, true, false);
    }
  }

  std::uint32_t node_choose(node const& search_node, rect const& search_rect,
                            std::uint32_t const depth) {
    auto const h = m_.path_hint_[depth];
    if (h < search_node.count_) {
      if (search_node.rects_[h].contains(search_rect)) {
        return h;
      }
    }

    // Take a quick look for the first node that contain the rect.
    for (auto i = 0U; i != search_node.count_; ++i) {
      if (search_node.rects_[i].contains(search_rect)) {
        m_.path_hint_[depth] = i;
        return i;
      }
    }

    // Fallback to using che "choose least enlargment" algorithm.
    auto const i = search_node.choose_least_enlargement(search_rect);
    m_.path_hint_[depth] = i;
    return i;
  }

  node& get_node(node_idx_t const node_id) { return nodes_[node_id]; }
  node const& get_node(node_idx_t const node_id) const {
    return nodes_[node_id];
  }

  node_idx_t node_new(kind const node_kind) {
    if (m_.free_list_ == node_idx_t::invalid()) {
      auto& new_node = nodes_.emplace_back();
      std::memset(static_cast<void*>(&new_node), 0, sizeof(node));
      new_node.kind_ = node_kind;
      return node_idx_t{nodes_.size() - 1U};
    } else {
      node_idx_t recycled_node_id = m_.free_list_;
      if (get_node(recycled_node_id).kind_ == kind::kEndFreeList) {
        m_.free_list_ = node_idx_t::invalid();
      } else {
        m_.free_list_ = node_idx_t(get_node(recycled_node_id).count_);
      }
      get_node(recycled_node_id).kind_ = node_kind;
      get_node(recycled_node_id).count_ = 0U;
      return recycled_node_id;
    }
  }

  template <typename Fn>
  bool node_search(node const& current_node, rect const& search_rect,
                   Fn&& fn) const {
    if (current_node.kind_ == kind::kLeaf) {
      for (auto i = 0U; i != current_node.count_; ++i) {
        if (current_node.rects_[i].intersects(search_rect)) {
          if (!fn(current_node.rects_[i].min_, current_node.rects_[i].max_,
                  current_node.data_[i])) {
            return false;
          }
        }
      }
      return true;
    }
    for (auto i = 0U; i != current_node.count_; ++i) {
      if (current_node.rects_[i].intersects(search_rect)) {
        if (!node_search(get_node(current_node.children_[i]), search_rect,
                         fn)) {
          return false;
        }
      }
    }
    return true;
  }

  template <typename Fn>
  void search(coord_t const& min, coord_t const& max, Fn&& fn) const {
    auto const r = rect{min, max};
    if (m_.root_ != node_idx_t::invalid()) {
      node_search(get_node(m_.root_), r, std::forward<Fn>(fn));
    }
  }

  /// Deletes a node and joins underflowing nodes to preserve rtree rules
  ///
  /// \param node_rect       The bounding rectangle of the current node
  /// \param delete_node_id  The current node id to check for deletion
  /// \param input_rect      The rectangle to search for
  /// \param depth           The current tree depth
  /// \param removed         Bool reference to indicate if a node was deleted
  /// \param shrunk          Bool reference to indicate if the tree has shrunk
  /// \param fn              A function to evaluate the current entry
  template <typename Fn>
  void node_delete(rect& node_rect, node_idx_t delete_node_id, rect& input_rect,
                   std::uint32_t const depth, bool& removed, bool& shrunk,
                   Fn&& fn) {
    removed = false;
    shrunk = false;
    auto& delete_node = get_node(delete_node_id);
    if (delete_node.kind_ == kind::kLeaf) {
      for (size_t i = 0; i < delete_node.count_; ++i) {
        // Skip to next loop iteration if function evaluate to false
        if (!fn(delete_node.rects_[i].min_, delete_node.rects_[i].max_,
                delete_node.data_[i])) {
          continue;
        }

        // Found the target item to delete.
        if (true) {
          delete_node.data_[i].~DataType();
        }
        delete_node.rects_[i] = delete_node.rects_[delete_node.count_ - 1];
        delete_node.data_[i] = delete_node.data_[delete_node.count_ - 1];
        delete_node.count_--;
        if (input_rect.onedge(node_rect)) {
          // The item rect was on the edge of the node rect.
          // We need to recalculate the node rect.
          node_rect = delete_node.bounding_box();
          // Notify the caller that we shrunk the rect.
          shrunk = true;
        }
        removed = true;
        return;
      }
      return;
    }

    auto h = m_.path_hint_[depth];
    auto crect = rect{};
    if (h < delete_node.count_) {
      if (delete_node.rects_[h].contains(input_rect)) {
        node_delete(delete_node.rects_[h], delete_node.children_[h], input_rect,
                    depth + 1, removed, shrunk, fn);
        if (removed) {
          goto removed;
        }
      }
    }
    h = 0;
    for (; h < delete_node.count_; h++) {
      if (!delete_node.rects_[h].contains(input_rect)) {
        continue;
      }
      crect = delete_node.rects_[h];
      node_delete(delete_node.rects_[h], delete_node.children_[h], input_rect,
                  depth + 1, removed, shrunk, fn);
      if (!removed) {
        continue;
      }
    removed:
      if (get_node(delete_node.children_[h]).count_ == 0) {
        // underflow
        // free the node, planned with a free_list: delete_node.children_[h]
        add_to_free_list(delete_node.children_[h]);
        delete_node.rects_[h] = delete_node.rects_[delete_node.count_ - 1];
        delete_node.children_[h] =
            delete_node.children_[delete_node.count_ - 1];
        delete_node.count_--;
        node_rect = delete_node.bounding_box();
        shrunk = true;
        return;
      }
      m_.path_hint_[depth] = h;
      if (shrunk) {
        shrunk = !delete_node.rects_[h].equals(crect);
        if (shrunk) {
          node_rect = delete_node.bounding_box();
        }
      }
      return;
    }
  }

  template <typename Fn>
  void delete_0(coord_t const& min, coord_t const& max, Fn&& fn) {
    auto input_rect = rect{min, max};

    if (m_.root_ == node_idx_t::invalid()) {
      return;
    }
    auto removed = false;
    auto shrunk = false;
    node_delete(m_.rect_, m_.root_, input_rect, 0, removed, shrunk,
                std::forward<Fn>(fn));
    if (!removed) {
      return;
    }
    m_.count_--;
    if (m_.count_ == 0) {
      // free the root node, planned with a free_list:
      add_to_free_list(m_.root_);
      m_.root_ = node_idx_t::invalid();
      m_.height_ = 0;
    } else {
      while (get_node(m_.root_).kind_ == kind::kBranch && m_.count_ == 1) {
        auto& prev = get_node(m_.root_);
        auto prev_id = m_.root_;
        m_.root_ = get_node(m_.root_).children_[0];
        prev.count_ = 0;
        // free the prev node, planned with a free_list:
        add_to_free_list(prev_id);
        m_.height_--;
      }
      if (shrunk) {
        m_.rect_ = get_node(m_.root_).bounding_box();
      }
    }
  }

  void delete_element(coord_t const& min, coord_t const& max,
                      DataType const& data) {
    return delete_0(min, max,
                    [min, max, &data, this](coord_t const& min_temp,
                                            coord_t const& max_temp,
                                            DataType& search_data) {
                      if (m_.rect_.coord_t_equal(min, min_temp) &&
                          m_.rect_.coord_t_equal(max, max_temp) &&
                          data == search_data) {
                        return true;
                      } else {
                        return false;
                      }
                    });
  }

  template <typename Fn>
  void delete_element_with_function(coord_t const& min, coord_t const& max,
                                    Fn&& fn) {
    return delete_0(min, max, std::forward<Fn>(fn));
  }

  void add_to_free_list(node_idx_t const node_id) {
    // Nothing but the link (and the end mark) of a free node is read again.
    // Its entries are cleared, so that a serialized tree holds nothing of them:
    // a node that is used again as a branch keeps the bytes of its entries.
    auto& n = get_node(node_id);
    auto* const entries = reinterpret_cast<std::uint8_t*>(&n.children_);
    std::memset(static_cast<void*>(&n.rects_), 0, sizeof(n.rects_));
    std::memset(
        entries, 0,
        sizeof(node) - static_cast<std::size_t>(
                           entries - reinterpret_cast<std::uint8_t*>(&n)));
    if (m_.free_list_ == node_idx_t::invalid()) {
      get_node(node_id).kind_ = kind::kEndFreeList;
    } else {
      get_node(node_id).count_ = to_idx(m_.free_list_);
    }
    m_.free_list_ = node_id;
  }

  /// Checks a loaded tree (whose members have been converted): if it returns
  /// true, searching and changing the tree only uses nodes and entries that
  /// exist.
  bool cista_is_consistent() const {
    // No node is used twice. So there are no cycles, and no node of the tree is
    // free.
    auto visited = std::vector<bool>(nodes_.size(), false);
    auto const visit = [&](node_idx_t const idx) -> node const* {
      auto const i = static_cast<std::size_t>(to_idx(idx));
      if (i >= visited.size() || visited[i]) {
        return nullptr;
      }
      visited[i] = true;
      return &get_node(idx);
    };

    auto n_entries = std::uint64_t{0U};
    if (m_.root_ == node_idx_t::invalid()) {
      if (m_.height_ != 0U) {
        return false;
      }
    } else if (m_.height_ == 0U ||  // every level of branches has a path hint
               m_.height_ > m_.path_hint_.size() + 1U ||
               !is_valid_subtree(visit, m_.root_,
                                 static_cast<std::uint32_t>(m_.height_),
                                 n_entries)) {
      return false;
    }
    if (m_.count_ != n_entries) {
      return false;
    }

    if (m_.free_list_ != node_idx_t::invalid()) {
      auto const* n = visit(m_.free_list_);
      while (n != nullptr && n->kind_ != kind::kEndFreeList) {
        n = visit(node_idx_t(n->count_));
      }
      return n != nullptr;
    }
    return true;
  }

  /// Adds the number of entries in the leaves to n_entries.
  template <typename Visit>
  bool is_valid_subtree(Visit const& visit, node_idx_t const idx,
                        std::uint32_t const height,
                        std::uint64_t& n_entries) const {
    auto const* const n = visit(idx);
    if (n == nullptr || n->count_ > MaxItems ||
        n->kind_ != (height == 1U ? kind::kLeaf : kind::kBranch)) {
      return false;
    }
    if (n->kind_ == kind::kLeaf) {
      n_entries += n->count_;
      return true;
    }
    if (n->count_ == 0U) {
      return false;  // inserting takes the first child if no other one is
                     // better
    }
    for (auto i = 0U; i != n->count_; ++i) {
      if (!is_valid_subtree(visit, n->children_[i], height - 1U, n_entries)) {
        return false;
      }
    }
    return true;
  }

  void write_meta(std::filesystem::path const& p) { write(p, m_); }
  void read_meta(std::filesystem::path const& p) { m_ = *read<meta>(p); }

  struct meta {
    rect rect_;
    node_idx_t root_{node_idx_t::invalid()};
    node_idx_t free_list_ = node_idx_t::invalid();
    SizeType count_{0U};
    SizeType height_{0U};
    array<std::uint32_t, 16U> path_hint_{};
  } m_;

  VectorType<node_idx_t, node> nodes_;
};

template <typename T, std::uint32_t Dims = 2U, typename NumType = float,
          std::uint32_t MaxItems = 64U, typename SizeType = std::uint32_t>
using mm_rtree = cista::basic_rtree<T, cista::mmap_vec_map, Dims, NumType,
                                    MaxItems, SizeType>;

namespace raw {

template <typename T, std::uint32_t Dims = 2U, typename NumType = float,
          std::uint32_t MaxItems = 64U, typename SizeType = std::uint32_t>
using rtree = basic_rtree<T, vector_map, Dims, NumType, MaxItems, SizeType>;

}

namespace offset {

template <typename T, std::uint32_t Dims = 2U, typename NumType = float,
          std::uint32_t MaxItems = 64U, typename SizeType = std::uint32_t>
using rtree = basic_rtree<T, vector_map, Dims, NumType, MaxItems, SizeType>;

}

}  // namespace cista
