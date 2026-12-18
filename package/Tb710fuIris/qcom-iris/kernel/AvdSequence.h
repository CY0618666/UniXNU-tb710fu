// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "AvdReplay.h"

namespace avd26 {
// Read only the sequence prefix needed to cross-check the Create request.
// Input is a bounded private copy. Parse one progressive 4:2:0 sequence.
class SequenceBits {
    const uint8_t *next;
    uint32_t left, zeros = 0, remaining = 0, current = 0;
    bool failed = false;

    bool refill() {
        if (!left) return false;
        if (zeros == 2 && *next == 3) {
            if (left < 2 || next[1] > 3) return false;
            --left;
            ++next;
            zeros = 0;
        }
        current = *next++;
        --left;
        zeros = current ? 0 : zeros + 1;
        remaining = 8;
        return true;
    }
public:
    SequenceBits(const uint8_t *p, uint32_t n) : next(p), left(n) {}
    bool ok() const { return !failed; }
    uint32_t read(unsigned count) {
        uint32_t value = 0;
        while (count--) {
            if (!remaining && !refill()) {
                failed = true;
                return 0;
            }
            value = (value << 1) | ((current >> --remaining) & 1);
        }
        return value;
    }
    uint32_t ue() {
        unsigned n = 0;
        while (!read(1)) {
            if (failed || ++n > 30) {
                failed = true;
                return 0;
            }
        }
        return ((1u << n) - 1) + read(n);
    }
};

struct Sequence {
    uint32_t width = 0, height = 0;
    uint8_t profile = 0, depth = 0, level = 0;

    bool crop(SequenceBits &r, uint32_t w, uint32_t h) {
        if (!w || !h || w > 8192 || h > 8192 || ((w | h) & 1)) return false;
        if (r.read(1)) {
            const auto left = r.ue(), right = r.ue(), top = r.ue(), bottom = r.ue();
            // Iris copies from the top left. No origin adjustment here.
            if (left || top || right >= w / 2 || bottom >= h / 2) return false;
            w -= right * 2;
            h -= bottom * 2;
        }
        if (!r.ok()) return false;
        width = w;
        height = h;
        return true;
    }

    bool avc(SequenceBits &r) {
        profile = uint8_t(r.read(8));
        depth = 8;
        r.read(8); // constraint flags
        level = uint8_t(r.read(8));
        if (r.ue() > 31) return false;
        if (profile == 100) {
            if (r.ue() != 1 || r.ue() || r.ue() || r.read(1) || r.read(1)) return false;
        } else if (profile != 66 && profile != 77) return false;
        if (r.ue() > 12) return false;
        const auto order = r.ue();
        if (!order) {
            if (r.ue() > 12) return false;
        } else if (order == 1) {
            r.read(1);
            r.ue(); r.ue(); // signed offsets consume the same code lengths
            const auto count = r.ue();
            if (count > 255) return false;
            for (unsigned i = 0; i < count; ++i) r.ue();
        } else if (order != 2) return false;
        if (r.ue() > 16) return false;
        r.read(1);
        const auto x = r.ue(), y = r.ue();
        if (x >= 256 || y >= 256 || !r.read(1)) return false;
        r.read(1);
        return crop(r, (x + 1) * 16, (y + 1) * 16);
    }

    bool hevc(SequenceBits &r) {
        r.read(4);
        const auto layers = r.read(3);
        r.read(1);
        if (layers > 6 || r.read(2)) return false;
        r.read(1);
        profile = uint8_t(r.read(5));
        const uint32_t compatible = r.read(32);
        // Main Still Picture. Keep the original VPS/SPS intact for
        // Iris. Only negotiate the Main path when the SPS explicitly
        // declares Main compatibility, with a single temporal layer.
        if (profile == 3) {
            if (layers || !(compatible & (1u << 30))) return false;
            profile = 1;
        } else if (profile != 1 && profile != 2) return false;
        const auto source = r.read(2);
        if (source == 1) return false; // interlaced only
        r.read(30); r.read(16);
        level = uint8_t(r.read(8));
        uint32_t flags[6] = {};
        for (unsigned i = 0; i < layers; ++i) flags[i] = r.read(2);
        if (layers) r.read(2 * (8 - layers));
        for (unsigned i = 0; i < layers; ++i) {
            if (flags[i] & 2) { r.read(32); r.read(32); r.read(24); }
            if (flags[i] & 1) r.read(8);
        }
        if (r.ue() > 15 || r.ue() != 1) return false;
        const uint32_t w = r.ue(), h = r.ue();
        if (!crop(r, w, h)) return false;
        const auto luma = r.ue(), chroma = r.ue();
        if (!r.ok() || chroma != luma || (luma && (profile != 2 || luma != 2))) return false;
        depth = uint8_t(8 + luma);
        return true;
    }

    static bool parse(Codec codec, const Configuration &config, Sequence &out) {
        const bool h = codec == Codec::HEVC;
        auto bytes = config.parameters;
        const auto len = config.lengthBytes;
        if ((!h && codec != Codec::AVC) || !bytes.data || !bytes.size || bytes.size > 4096 ||
            (len != 1 && len != 2 && len != 4)) return false;
        Sequence seq{};
        bool haveSps = false, havePps = false, haveVps = !h;
        while (bytes.size) {
            if (bytes.size < len) return false;
            uint32_t size = 0;
            for (unsigned i = 0; i < len; ++i) size = (size << 8) | bytes.data[i];
            bytes.data += len;
            bytes.size -= len;
            const unsigned header = h ? 2 : 1;
            if (size <= header || size > bytes.size || (bytes.data[0] & 0x80)) return false;
            if (h && ((bytes.data[0] & 1) || bytes.data[1] != 1)) return false;
            const unsigned type = h ? (bytes.data[0] >> 1) : (bytes.data[0] & 31);
            if (type == (h ? 33u : 7u)) {
                SequenceBits r(bytes.data + header, size - header);
                if (haveSps || !(h ? seq.hevc(r) : seq.avc(r))) return false;
                haveSps = true;
            } else if (type == (h ? 34u : 8u)) havePps = true;
            else if (h && type == 32) haveVps = true;
            else if (type != (h ? 39u : 6u)) return false;
            bytes.data += size;
            bytes.size -= size;
        }
        if (!haveSps || !havePps || !haveVps || seq.width != config.width ||
            ((seq.height + 15u) & ~15u) != config.codedHeight) return false;
        out = seq;
        return true;
    }
};
}
