// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>

namespace iris {
// Offsets are relative to one already mapped allocation. The caller owns
// both mappings and synchronizes DMA before and after the copy.
struct Plane {
    uint64_t offset, stride, rows;
};

struct Picture {
    uint64_t bytes;
    Plane y, uv;
    bool p010;

    bool fits(uint32_t width, uint32_t height) const {
        if (!width || !height) return false;
        const uint64_t uvRows = (uint64_t(height) + 1) / 2;
        const uint64_t uvSamples = (uint64_t(width) + 1) & ~uint64_t(1);
        const unsigned step = p010 ? 2 : 1;
        // Only accept Y followed by UV. Padding and a gap are both legal.
        return y.offset <= uv.offset && uv.offset <= bytes &&
               y.rows >= height && uv.rows >= uvRows &&
               y.stride >= uint64_t(width) * step && uv.stride >= uvSamples * step &&
               height <= (uv.offset - y.offset) / y.stride &&
               uvRows <= (bytes - uv.offset) / uv.stride;
    }
};

// Linear NV12/P010, little-endian. Only copy active pixels. Never expose
// row padding or the VPU's extra scanlines through the destination.
inline bool copyPicture(uint32_t width, uint32_t height,
                        const Picture &src, const uint8_t *in,
                        const Picture &dst, uint8_t *out) {
    if (!in || !out || !src.fits(width, height) || !dst.fits(width, height)) return false;
    auto copy = [&](Plane a, Plane b, uint64_t samples, uint64_t rows) {
        const uint64_t active = samples * (src.p010 ? 2u : 1u);
        if (src.p010 == dst.p010 && a.stride == active && b.stride == active) {
            __builtin_memcpy(out + b.offset, in + a.offset, rows * active);
            return;
        }
        for (uint64_t row = 0; row < rows; ++row) {
            const uint8_t *p = in + a.offset + row * a.stride;
            uint8_t *q = out + b.offset + row * b.stride;
            if (src.p010 == dst.p010) {
                __builtin_memcpy(q, p, active);
            } else if (src.p010) {
                for (uint64_t x = 0; x < samples; ++x) q[x] = p[2*x+1];
            } else {
                for (uint64_t x = 0; x < samples; ++x) {
                    q[2*x] = 0;
                    q[2*x+1] = p[x];
                }
            }
        }
    };
    copy(src.y, dst.y, width, height);
    copy(src.uv, dst.uv, (uint64_t(width) + 1) & ~uint64_t(1), (uint64_t(height) + 1) / 2);
    return true;
}
}
