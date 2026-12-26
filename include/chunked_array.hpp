#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <utility>
#include <vector>

namespace hk3ds {

// Array that needs no single large heap block. Trial of the Fool has 5735 room objects: one std::vector of them takes
// 1.6 MB in one piece, which the PSP-1000 heap no longer has after a dozen rooms although 3 MB are free. Up to Flat
// elements (every other room) stay in one block with the speed of a vector; more are kept in blocks of 128.
template<class T> class ChunkedArray {
    static constexpr std::size_t Shift = 7, Block = std::size_t(1) << Shift, Mask = Block - 1, Flat = 1024;
    std::vector<std::vector<T>> blocks_;
    T* flat_ = nullptr;  // the one block while size and reserve are at most Flat
    std::size_t size_ = 0;

    void split() {  // one block -> blocks of 128
        std::vector<T> old;
        if (!blocks_.empty()) old.swap(blocks_[0]);
        blocks_.clear(); flat_ = nullptr;
        for (std::size_t i = 0; i < old.size(); ++i) {
            if (!(i & Mask)) { blocks_.emplace_back(); blocks_.back().reserve(Block); }
            blocks_.back().push_back(std::move(old[i]));
        }
        split_ = true;
    }
    bool split_ = false;

    // Loops: a pointer that looks at the block table only at the end of a block.
    template<class V> class Walker {
        V* at_;
        V* stop_;
        const std::vector<T>* block_;
        const std::vector<T>* last_;
        [[gnu::noinline]] void next() {
            if (block_ == last_) return;
            ++block_;
            at_ = const_cast<V*>(block_->data()); stop_ = at_ + block_->size();
        }
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = V*;
        using reference = V&;
        Walker(V* at, V* stop, const std::vector<T>* block, const std::vector<T>* last) : at_(at), stop_(stop), block_(block), last_(last) {}
        reference operator*() const { return *at_; }
        pointer operator->() const { return at_; }
        [[gnu::always_inline]] Walker& operator++() { if (++at_ == stop_) next(); return *this; }
        Walker operator++(int) { auto old = *this; ++*this; return old; }
        friend bool operator==(const Walker& a, const Walker& b) { return a.at_ == b.at_; }
        friend bool operator!=(const Walker& a, const Walker& b) { return a.at_ != b.at_; }
    };
    std::size_t used() const { return flat_ ? 1 : (size_ + Mask) >> Shift; }
    template<class V> Walker<V> first() const {
        if (flat_) return {flat_, nullptr, nullptr, nullptr};  // no block to change to
        if (!size_) return {nullptr, nullptr, nullptr, nullptr};
        auto* at = const_cast<V*>(blocks_[0].data());
        return {at, at + blocks_[0].size(), &blocks_[0], &blocks_[used() - 1]};
    }
    template<class V> Walker<V> last() const {
        if (flat_) return {flat_ + size_, nullptr, nullptr, nullptr};
        if (!size_) return {nullptr, nullptr, nullptr, nullptr};
        const auto& block = blocks_[used() - 1];
        auto* end = const_cast<V*>(block.data()) + block.size();
        return {end, end, &block, &block};
    }
    // Sorting only.
    template<class V, class A> class Iterator {
        A* array_ = nullptr;
        std::size_t index_ = 0;
        V* at_ = nullptr;  // the element itself: a loop only looks at the block table once every 128 elements
    public:
        using iterator_category = std::random_access_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = V*;
        using reference = V&;
        Iterator() = default;
        Iterator(A* array, std::size_t index) : array_(array), index_(index), at_(index < array->size_ ? &(*array)[index] : nullptr) {}
        reference operator*() const { return *at_; }
        pointer operator->() const { return at_; }
        reference operator[](difference_type n) const { return (*array_)[std::size_t(difference_type(index_) + n)]; }
        Iterator& operator++() { ++index_; if (index_ & Mask) ++at_; else *this = Iterator(array_, index_); return *this; }
        Iterator operator++(int) { auto old = *this; ++*this; return old; }
        Iterator& operator--() { return *this = Iterator(array_, index_ - 1); }
        Iterator operator--(int) { auto old = *this; --*this; return old; }
        Iterator& operator+=(difference_type n) { return *this = Iterator(array_, std::size_t(difference_type(index_) + n)); }
        Iterator& operator-=(difference_type n) { return *this += -n; }
        friend Iterator operator+(Iterator i, difference_type n) { return i += n; }
        friend Iterator operator+(difference_type n, Iterator i) { return i += n; }
        friend Iterator operator-(Iterator i, difference_type n) { return i -= n; }
        friend difference_type operator-(const Iterator& a, const Iterator& b) { return difference_type(a.index_) - difference_type(b.index_); }
        friend bool operator==(const Iterator& a, const Iterator& b) { return a.index_ == b.index_; }
        friend bool operator!=(const Iterator& a, const Iterator& b) { return a.index_ != b.index_; }
        friend bool operator<(const Iterator& a, const Iterator& b) { return a.index_ < b.index_; }
        friend bool operator>(const Iterator& a, const Iterator& b) { return a.index_ > b.index_; }
        friend bool operator<=(const Iterator& a, const Iterator& b) { return a.index_ <= b.index_; }
        friend bool operator>=(const Iterator& a, const Iterator& b) { return a.index_ >= b.index_; }
    };
public:
    using value_type = T;
    using iterator = Walker<T>;
    using const_iterator = Walker<const T>;

    ChunkedArray() = default;
    ChunkedArray(const ChunkedArray&) = delete;
    ChunkedArray& operator=(const ChunkedArray&) = delete;

    std::size_t size() const { return size_; }
    bool empty() const { return !size_; }
    T& operator[](std::size_t i) { return flat_ ? flat_[i] : blocks_[i >> Shift][i & Mask]; }
    const T& operator[](std::size_t i) const { return flat_ ? flat_[i] : blocks_[i >> Shift][i & Mask]; }
    iterator begin() { return first<T>(); }
    iterator end() { return last<T>(); }
    const_iterator begin() const { return first<const T>(); }
    const_iterator end() const { return last<const T>(); }
    template<class Less> void sort(Less less) {
        using Sorted = Iterator<T, ChunkedArray>;
        if (flat_) std::sort(flat_, flat_ + size_, less);
        else std::sort(Sorted(this, 0), Sorted(this, size_), less);
    }

    // Gives the memory back: a room change clears first, and the next room's tables need the space.
    void clear() { std::vector<std::vector<T>>().swap(blocks_); flat_ = nullptr; split_ = false; size_ = 0; }
    void reserve(std::size_t n) {
        if (!n) return;
        if (!split_ && n <= Flat) {
            if (blocks_.empty()) blocks_.emplace_back();
            blocks_[0].reserve(n);
            flat_ = blocks_[0].data();
            return;
        }
        if (!split_) split();
        if (blocks_.size() < (n + Mask) >> Shift) blocks_.resize((n + Mask) >> Shift);
        for (std::size_t b = 0; b << Shift < n; ++b) blocks_[b].reserve(std::min(Block, n - (b << Shift)));
    }
    void resize(std::size_t n) {
        reserve(n);
        if (flat_) { blocks_[0].resize(n); size_ = n; return; }
        blocks_.resize((n + Mask) >> Shift);
        for (std::size_t b = 0; b < blocks_.size(); ++b) blocks_[b].resize(std::min(Block, n - (b << Shift)));
        size_ = n;
    }
    template<class... Args> T& emplace_back(Args&&... args) {
        if (!split_ && size_ < Flat) {
            if (blocks_.empty()) blocks_.emplace_back();
            blocks_[0].emplace_back(std::forward<Args>(args)...);
            flat_ = blocks_[0].data();
            return flat_[size_++];
        }
        if (!split_) split();
        if (blocks_.size() <= size_ >> Shift) blocks_.emplace_back();
        auto& block = blocks_[size_ >> Shift];
        block.emplace_back(std::forward<Args>(args)...);
        ++size_;
        return block.back();
    }
    // Position of an element of this array, -1 for any other object.
    int indexOf(const T& item) const {
        const std::less<const T*> before;
        if (flat_) return before(&item, flat_) || !before(&item, flat_ + size_) ? -1 : int(&item - flat_);
        for (std::size_t b = 0; b < blocks_.size(); ++b)
            if (!blocks_[b].empty() && !before(&item, blocks_[b].data()) && before(&item, blocks_[b].data() + blocks_[b].size()))
                return int((b << Shift) + std::size_t(&item - blocks_[b].data()));
        return -1;
    }
    // Position of the element with this owner in an array sorted by owner, -1 without one.
    template<class Owner> int findOwner(Owner owner) const {
        if (!size_) return -1;
        const T* at = flat_;
        std::size_t count = size_, base = 0;
        if (!at) {  // first the block, then the element inside it
            std::size_t low = 0, high = used();
            while (high - low > 1) {
                const std::size_t middle = (low + high) / 2;
                if (owner < blocks_[middle][0].owner) high = middle; else low = middle;
            }
            at = blocks_[low].data(); count = blocks_[low].size(); base = low << Shift;
        }
        const T* const begin = at;
        const T* const end = at + count;
        while (count) {
            const std::size_t half = count / 2;
            const T* const middle = at + half;
            if (middle->owner < owner) { at = middle + 1; count -= half + 1; } else count = half;
        }
        return at != end && at->owner == owner ? int(base + std::size_t(at - begin)) : -1;
    }
};

}  // namespace hk3ds
