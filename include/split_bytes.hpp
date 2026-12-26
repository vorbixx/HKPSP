#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hk3ds {

// One file held in two heap blocks and read as if it were whole. room-objects.bin of Trial of the Fool is 1 MB; its object
// records and the sections after them load separately, so the PSP-1000 never needs the whole file in one piece.
// The split is always at a record's end: a pointer from data() + offset is valid up to the end of its own block.
struct SplitBytes {
    const std::vector<std::uint8_t>& head;
    const std::vector<std::uint8_t>& tail;
    struct Start {
        const SplitBytes& bytes;
        template<class Offset> const std::uint8_t* operator+(Offset offset) const {
            const auto at = std::size_t(offset);
            const auto n = bytes.head.size();
            return at < n || bytes.tail.empty() ? bytes.head.data() + at : bytes.tail.data() + (at - n);
        }
        operator const std::uint8_t*() const { return bytes.head.data(); }
    };
    Start data() const { return {*this}; }
    std::size_t size() const { return head.size() + tail.size(); }
    bool empty() const { return !size(); }
    const std::uint8_t& operator[](std::size_t at) const { return at < head.size() ? head[at] : tail[at - head.size()]; }
};

}  // namespace hk3ds
