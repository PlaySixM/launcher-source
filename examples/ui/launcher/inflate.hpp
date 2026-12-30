#pragma once
// Unpacks DEFLATE data. Written from the format's description, RFC 1951 ("DEFLATE Compressed Data Format Specification");
// the paragraph numbers below are that document's. The same file is in SixM and in the launcher.
//
// For data from outside: every read stays inside the input, the output never grows past the caller's limit, and damaged
// data is refused with a reason. No recursion and no memory of its own besides the output.
#include <array>
#include <cstddef>
#include <cstdint>

namespace sixm {

class Inflater {
  public:
    Inflater(const std::uint8_t *data, std::size_t size) : begin_(data), next_(data), end_(data + size) {}

    /// Appends the unpacked bytes to `out` (a vector or string of bytes), at most `limit` in all. nullptr: done; else what
    /// is wrong, as the end of a sentence that starts with "the compressed data".
    template <class Out> const char *run(Out &out, std::uint64_t limit) {
        for (bool final = false; !final;) {  // 3.2.3: a block starts with BFINAL and BTYPE
            final = take(1) != 0;
            const char *wrong = nullptr;
            switch (take(2)) {
            case 0: wrong = stored(out, limit); break;
            case 1: wrong = compressed(out, limit, fixedCodes()); break;
            case 2: {
                Codes codes;
                wrong = readCodes(codes);
                if (!wrong) wrong = compressed(out, limit, codes);
                break;
            }
            default: wrong = "has an invalid block type";
            }
            if (borrowed_ > held_) return "is cut off";
            if (wrong) return wrong;
        }
        return nullptr;
    }

    /// Where the input goes on after the last block (the next whole byte).
    std::size_t position() const { return static_cast<std::size_t>(next_ - begin_) - (held_ - borrowed_) / 8; }

    static constexpr const char *tooLong = "is longer than expected";

  private:
    static constexpr unsigned longest = 15;  // bits of the longest code, 3.2.7

    // A prefix code (3.2.2). Codes of one length are consecutive numbers, and longer codes come after shorter ones when all
    // are written from the same first bit. So the first `longest` bits of the input, read as one number, tell the length:
    // it is the first one whose `end` is larger.
    struct Code {
        std::array<std::uint32_t, longest + 1> end{};    // one past the length's last code, filled up to `longest` bits
        std::array<std::uint32_t, longest + 1> first{};  // the length's first code
        std::array<std::uint16_t, longest + 1> at{};     // where the length's symbols begin
        std::array<std::uint16_t, 288> symbols{};        // by length, then by value

        bool assign(const std::uint8_t *lengths, unsigned n) {
            std::array<std::uint16_t, longest + 1> howMany{};
            for (unsigned i = 0; i < n; ++i)
                if (lengths[i]) ++howMany[lengths[i]];
            std::uint32_t code = 0;
            unsigned placed = 0;
            for (unsigned bits = 1; bits <= longest; ++bits) {
                code = (code + howMany[bits - 1]) << 1;
                if (code + howMany[bits] > (1u << bits)) return false;  // more codes than the length has room for
                first[bits] = code;
                end[bits] = (code + howMany[bits]) << (longest - bits);
                at[bits] = static_cast<std::uint16_t>(placed);
                for (unsigned i = 0; howMany[bits] && i < n; ++i)
                    if (lengths[i] == bits) symbols[placed++] = static_cast<std::uint16_t>(i);
            }
            return true;
        }
    };
    struct Codes {
        Code literals, distances;
    };

    // ---- bits: the first bit of a byte is its lowest (3.1.1). Past the end come zeros, counted in borrowed_.
    void fill(unsigned count) {
        while (held_ < count) {
            if (next_ != end_) window_ |= std::uint64_t(*next_++) << held_;
            else borrowed_ += 8;
            held_ += 8;
        }
    }
    void drop(unsigned count) {
        window_ >>= count;
        held_ -= count;
    }
    std::uint32_t take(unsigned count) {  // at most 16
        fill(count);
        const auto value = static_cast<std::uint32_t>(window_ & ((std::uint64_t(1) << count) - 1));
        drop(count);
        return value;
    }
    bool cutOff() const { return borrowed_ > held_; }  // a bit past the end was used

    // Codes are packed from their highest bit (3.1.1), so the window's bits are turned round to compare them.
    int symbol(const Code &code) {
        fill(longest);
        std::uint32_t ahead = 0;
        for (unsigned i = 0; i < longest; i += 5) ahead = (ahead << 5) | turned((window_ >> i) & 31);
        for (unsigned bits = 1; bits <= longest; ++bits)
            if (ahead < code.end[bits]) {
                drop(bits);
                return code.symbols[code.at[bits] + (ahead >> (longest - bits)) - code.first[bits]];
            }
        return -1;
    }
    static std::uint32_t turned(std::uint64_t five) {
        static constexpr auto table = [] {
            std::array<std::uint8_t, 32> t{};
            for (unsigned v = 0; v < 32; ++v)
                for (unsigned bit = 0; bit < 5; ++bit)
                    if (v >> bit & 1) t[v] = static_cast<std::uint8_t>(t[v] | 16 >> bit);
            return t;
        }();
        return table[static_cast<std::size_t>(five)];
    }

    // ---- blocks
    template <class Out> static void put(Out &out, std::uint8_t byte) { out.push_back(static_cast<typename Out::value_type>(byte)); }

    template <class Out> const char *stored(Out &out, std::uint64_t limit) {  // 3.2.4
        drop(held_ % 8);
        const std::uint32_t size = take(16), check = take(16);
        if (cutOff()) return "is cut off";
        if ((size ^ check) != 0xFFFF) return "has a broken stored block";
        if (size > limit - out.size()) return tooLong;
        for (std::uint32_t i = 0; i < size; ++i) {
            put(out, static_cast<std::uint8_t>(take(8)));
            if (cutOff()) return "is cut off";
        }
        return nullptr;
    }

    template <class Out> const char *compressed(Out &out, std::uint64_t limit, const Codes &codes) {  // 3.2.5
        for (;;) {
            const int s = symbol(codes.literals);
            if (cutOff()) return "is cut off";
            if (s < 0) return "has an invalid code";
            if (s == 256) return nullptr;
            if (s < 256) {
                if (out.size() >= limit) return tooLong;
                put(out, static_cast<std::uint8_t>(s));
                continue;
            }
            // Lengths: 257-264 are 3-10; from there every four symbols share one more extra bit. 285 is 258 alone.
            std::uint32_t length = static_cast<std::uint32_t>(s) - 257;
            if (length > 28) return "has an invalid length";
            if (length == 28) length = 258;
            else if (length < 8) length += 3;
            else {
                const unsigned extra = length / 4 - 1;
                length = ((4 + length % 4) << extra) + 3 + take(extra);
            }
            // Distances: 0-3 are 1-4; from there every two symbols share one more extra bit.
            const int d = symbol(codes.distances);
            if (cutOff()) return "is cut off";
            if (d < 0) return "has an invalid code";
            if (d > 29) return "has an invalid distance";
            std::uint32_t distance = static_cast<std::uint32_t>(d) + 1;
            if (d > 3) {
                const unsigned extra = static_cast<unsigned>(d) / 2 - 1;
                distance = ((2 + static_cast<std::uint32_t>(d) % 2) << extra) + 1 + take(extra);
            }
            if (cutOff()) return "is cut off";
            if (distance > out.size()) return "refers before its start";
            if (length > limit - out.size()) return tooLong;
            while (length--) put(out, static_cast<std::uint8_t>(out[out.size() - distance]));  // may reach what it just wrote
        }
    }

    static const Codes &fixedCodes() {  // 3.2.6
        static const Codes codes = [] {
            std::array<std::uint8_t, 288> lengths{};
            for (unsigned i = 0; i < lengths.size(); ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            Codes c;
            (void)c.literals.assign(lengths.data(), 288);
            lengths.fill(5);
            (void)c.distances.assign(lengths.data(), 32);
            return c;
        }();
        return codes;
    }

    const char *readCodes(Codes &codes) {  // 3.2.7
        const unsigned literals = take(5) + 257, distances = take(5) + 1, given = take(4) + 4;
        if (literals > 286 || distances > 30) return "has too many codes";
        static constexpr std::uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        std::array<std::uint8_t, 19> small{};
        for (unsigned i = 0; i < given; ++i) small[order[i]] = static_cast<std::uint8_t>(take(3));
        Code lengthCode;
        if (!lengthCode.assign(small.data(), 19)) return "has an over-full code";
        std::array<std::uint8_t, 286 + 30> lengths{};
        for (unsigned filled = 0; filled < literals + distances;) {
            const int s = symbol(lengthCode);
            if (cutOff()) return "is cut off";
            if (s < 0) return "has an invalid code";
            if (s < 16) {
                lengths[filled++] = static_cast<std::uint8_t>(s);
                continue;
            }
            if (s == 16 && !filled) return "repeats nothing";
            const std::uint8_t value = s == 16 ? lengths[filled - 1] : std::uint8_t(0);
            const unsigned times = s == 16 ? 3 + take(2) : s == 17 ? 3 + take(3) : 11 + take(7);
            if (times > literals + distances - filled) return "has too many code lengths";
            for (unsigned i = 0; i < times; ++i) lengths[filled++] = value;
        }
        if (!lengths[256]) return "has no end code";
        if (!codes.literals.assign(lengths.data(), literals) || !codes.distances.assign(lengths.data() + literals, distances))
            return "has an over-full code";
        return nullptr;
    }

    const std::uint8_t *begin_, *next_, *end_;
    std::uint64_t window_ = 0;
    unsigned held_ = 0, borrowed_ = 0;  // bits in the window, and how many of them are made up
};

}  // namespace sixm
