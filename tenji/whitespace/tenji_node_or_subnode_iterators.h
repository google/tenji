// Copyright 2026 Google LLC.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef TENJI_WHITESPACE_TENJI_NODE_OR_SUBNODE_ITERATORS_H_
#define TENJI_WHITESPACE_TENJI_NODE_OR_SUBNODE_ITERATORS_H_

#include <cstddef>
#include <iterator>
#include <limits>
#include <variant>

#include "absl/log/check.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "tenji/kanji_numerals.h"

namespace tenji::whitespace_internal {

// For Tenji whitespace insertion feature generation we want to treat
// certain nodes in their entirety (e.g. numbers), while for others we want to
// treat each subnode separately (e.g. a single node for a person's full name
// with 2 subnodes, one for first name and one for the last name).
template <typename MecariNodeT>
struct NodeAndSubNode {
  using SubNodeT = typename MecariNodeT::value_type;
  const MecariNodeT* node;
  const SubNodeT* subnode;

  bool operator==(const NodeAndSubNode& other) const {
    return node == other.node && subnode == other.subnode;
  }
};

// Sentinel representing a converted pure kanji numeral span (which may span
// multiple Mecari nodes) so whitespace features emit `<NUM>` for it.
struct KanjiNumeralNode {
  bool operator==(const KanjiNumeralNode& other) const = default;
};

template <typename MecariNodeT>
using NodeOrSubNode = std::variant<NodeAndSubNode<MecariNodeT>,
                                   const MecariNodeT*, KanjiNumeralNode>;

bool IsNumericNodeSurface(absl::string_view str);

template <typename MecariNodeT>
bool IsNumericNode(const MecariNodeT& node) {
  return IsNumericNodeSurface(node.surface());
}

template <typename MecariNodeT>
bool ShouldTreatAsSingleNodeWhitespaceInsertionCandidate(
    const MecariNodeT& node) {
  return node.subnodes.empty() || whitespace_internal::IsNumericNode(node);
}

// Iterator that iterates over nodes or subnodes depending on
// `ShouldTreatAsSingleNodeWhitespaceInsertionCandidate`.
template <typename MecariNodeT>
class TenjiNodeOrSubNodeIterator {
  using SubNodeT = typename MecariNodeT::value_type;
  static constexpr size_t kEndSubnodeIndex = std::numeric_limits<size_t>::max();

 public:
  using iterator_category = std::bidirectional_iterator_tag;
  using value_type = NodeOrSubNode<MecariNodeT>;

  // Yields results by-value rather than by-reference in order to support
  // `std::reverse_iterator`, which returns the result of `operator*` on a
  // temporary object, which is then immediately destroyed.
  // Returning by value is allowed since C++20;
  using reference = value_type;
  using pointer = std::nullptr_t;

  using difference_type = std::ptrdiff_t;

  TenjiNodeOrSubNodeIterator() = default;

  TenjiNodeOrSubNodeIterator(
      absl::Span<const MecariNodeT* const> nodes, size_t node_index,
      size_t subnode_index,
      absl::Span<const KanjiNumeralSpan> kanji_numeral_spans = {})
      : nodes_(nodes),
        kanji_numeral_spans_(kanji_numeral_spans),
        node_index_(node_index),
        subnode_index_(subnode_index) {
#ifndef NDEBUG
    if (nodes.empty()) {
      DCHECK_EQ(node_index, 0);
      DCHECK_EQ(subnode_index, 0);
    } else {
      DCHECK_LT(node_index, nodes.size());
      if (node_index + 1 == nodes.size()) {
        DCHECK(subnode_index == kEndSubnodeIndex ||
               nodes[node_index]->subnodes.empty() ||
               subnode_index < nodes.back()->subnodes.size());
      } else {
        DCHECK(nodes[node_index]->subnodes.empty() ||
               subnode_index < nodes[node_index]->subnodes.size());
      }
    }
#endif
    if (at_end()) {
      is_whole_node_ = true;
      current_kanji_span_ = nullptr;
    } else {
      UpdateIsWholeNode();
    }
  }

  static TenjiNodeOrSubNodeIterator<MecariNodeT> end(
      absl::Span<const MecariNodeT* const> nodes,
      absl::Span<const KanjiNumeralSpan> kanji_numeral_spans = {}) {
    size_t node_index, subnode_index;
    if (nodes.empty()) {
      node_index = 0;
      subnode_index = 0;
    } else {
      node_index = nodes.size() - 1;
      subnode_index = kEndSubnodeIndex;
    }
    return TenjiNodeOrSubNodeIterator<MecariNodeT>(
        nodes, node_index, subnode_index, kanji_numeral_spans);
  }

  TenjiNodeOrSubNodeIterator(
      const TenjiNodeOrSubNodeIterator<MecariNodeT>& other) = default;

  value_type operator*() const {
    DCHECK(!at_end());
    if (current_kanji_span_ != nullptr) return KanjiNumeralNode{};
    if (is_whole_node_) return nodes_[node_index_];
    return NodeAndSubNode<MecariNodeT>{
        nodes_[node_index_], &nodes_[node_index_]->subnodes[subnode_index_]};
  }

  TenjiNodeOrSubNodeIterator<MecariNodeT>& operator++() {
    DCHECK(!at_end());
    DCHECK_LT(node_index_, nodes_.size());
    if (current_kanji_span_ != nullptr) {
      DCHECK_LE(current_kanji_span_->end_node, nodes_.size());
      if (current_kanji_span_->end_node >= nodes_.size()) {
        node_index_ = nodes_.size() - 1;
        subnode_index_ = kEndSubnodeIndex;
        is_whole_node_ = true;
        current_kanji_span_ = nullptr;
      } else {
        node_index_ = current_kanji_span_->end_node;
        subnode_index_ = 0;
        UpdateIsWholeNode();
      }
    } else if (is_whole_node_) {
      if (node_index_ + 1 == nodes_.size()) {
        subnode_index_ = kEndSubnodeIndex;
        is_whole_node_ = true;
      } else {
        ++node_index_;
        subnode_index_ = 0;
        UpdateIsWholeNode();
      }
    } else {
      DCHECK_LT(subnode_index_, nodes_[node_index_]->subnodes.size());
      if (subnode_index_ + 1 == nodes_[node_index_]->subnodes.size() &&
          node_index_ + 1 == nodes_.size()) {
        subnode_index_ = kEndSubnodeIndex;
        is_whole_node_ = true;
      } else if (subnode_index_ + 1 == nodes_[node_index_]->subnodes.size()) {
        ++node_index_;
        subnode_index_ = 0;
        UpdateIsWholeNode();
      } else {
        ++subnode_index_;
      }
    }
    return *this;
  }

  [[maybe_unused]] TenjiNodeOrSubNodeIterator<MecariNodeT> operator++(int) {
    auto copy = *this;
    ++(*this);
    return copy;
  }

  TenjiNodeOrSubNodeIterator<MecariNodeT>& operator--() {
    DCHECK(!(node_index_ == 0 && subnode_index_ == 0));
    if (is_whole_node_) {
      if (subnode_index_ != kEndSubnodeIndex) {
        // End nodes already have `node_index_ == nodes_.size() - 1`.
        --node_index_;
      }
      UpdateIsWholeNode();
      subnode_index_ = is_whole_node_ ? 0 : GetLastSubnodeIndex(node_index_);
    } else {
      if (subnode_index_ != 0) {
        --subnode_index_;
      } else {
        --node_index_;
        UpdateIsWholeNode();
        subnode_index_ = is_whole_node_ ? 0 : GetLastSubnodeIndex(node_index_);
      }
    }
    return *this;
  }

  [[maybe_unused]] TenjiNodeOrSubNodeIterator<MecariNodeT> operator--(int) {
    auto copy = *this;
    --(*this);
    return copy;
  }

  bool operator==(const TenjiNodeOrSubNodeIterator<MecariNodeT>& rhs) const {
    return node_index_ == rhs.node_index_ &&
           subnode_index_ == rhs.subnode_index_;
  }

  bool operator!=(const TenjiNodeOrSubNodeIterator<MecariNodeT>& rhs) const {
    return !(*this == rhs);
  }

 private:
  bool at_begin() const { return node_index_ == 0 && subnode_index_ == 0; }
  bool at_end() const {
    return nodes_.empty() ? at_begin() : subnode_index_ == kEndSubnodeIndex;
  }

  size_t GetLastSubnodeIndex(size_t node_index) const {
    return nodes_[node_index]->subnodes.empty()
               ? 0
               : nodes_[node_index]->subnodes.size() - 1;
  }

  void UpdateIsWholeNode() {
    current_kanji_span_ =
        FindPureKanjiNumeralSpanContaining(kanji_numeral_spans_, node_index_);
    if (current_kanji_span_ != nullptr) {
      node_index_ = current_kanji_span_->begin_node;
      subnode_index_ = 0;
      is_whole_node_ = true;
      return;
    }
    is_whole_node_ = ShouldTreatAsSingleNodeWhitespaceInsertionCandidate(
        *nodes_[node_index_]);
  }

  absl::Span<const MecariNodeT* const> nodes_;
  absl::Span<const KanjiNumeralSpan> kanji_numeral_spans_;

  // The index of the node within `nodes_`.
  size_t node_index_ = 0;

  // For whole nodes, this is always 0. For subnodes, this is the index of the
  // subnode within the node's subnodes.
  size_t subnode_index_ = 0;

  // If true, the current element is a whole node. Otherwise, it is a subnode.
  // `end` iterators have this set to `true`.
  bool is_whole_node_ = true;

  // Non-null when currently positioned on a pure kanji numeral span.
  const KanjiNumeralSpan* current_kanji_span_ = nullptr;
};

template <typename MecariNodeT>
using ReverseTenjiNodeOrSubNodeIterator =
    std::reverse_iterator<TenjiNodeOrSubNodeIterator<MecariNodeT>>;

}  // namespace tenji::whitespace_internal

#endif  // TENJI_WHITESPACE_TENJI_NODE_OR_SUBNODE_ITERATORS_H_
