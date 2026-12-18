// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "AvdDispatch.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

using namespace avd26;

static void put(uint8_t *p, uint32_t v) { memcpy(p, &v, sizeof v); }

static void check(Codec codec, unsigned w, unsigned h, unsigned profile, unsigned depth,
                  std::initializer_list<const char *> nals) {
    const UserParserProfile abi{0x1a, 0, 1, 0, 0x100000};
    for (unsigned len : {1, 2, 4}) {
        uint8_t data[512] = {}, create[464] = {};
        unsigned count = 0;
        for (const char *nal : nals) {
            unsigned size = unsigned(strlen(nal)) / 2;
            assert(count + len + size <= sizeof data && size < 256);
            count += len;
            data[count - 1] = uint8_t(size);
            auto hex = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            for (unsigned i = 0; i < size; ++i)
                data[count++] = uint8_t(hex(nal[2*i]) * 16 + hex(nal[2*i+1]));
        }
        put(create, w);
        put(create + 4, (h + 15u) & ~15u);
        put(create + 8, count | len << 24);
        put(create + 12, len);
        create[0x11c] = 6;
        create[0x15c] = uint8_t(codec);
        Bytes request{create, sizeof create};
        Configuration cfg{};
        Stream s{};
        assert(configuration(request, {data, count}, cfg));
        assert(Stream::negotiate(abi, request, cfg, s));
        assert(s.width == w && s.height == h && s.profileId == profile && s.depth == depth);
        for (unsigned n = 0; n < count; ++n) {
            cfg.parameters.size = n;
            assert(!Stream::negotiate(abi, request, cfg, s));
        }
        cfg.parameters.size = count;
        data[len] |= 0x80;
        assert(!Stream::negotiate(abi, request, cfg, s));
        data[len] &= 0x7f;
        ++cfg.width;
        assert(!Stream::negotiate(abi, request, cfg, s));
        --cfg.width;
        cfg.codedHeight += 16;
        assert(!Stream::negotiate(abi, request, cfg, s));
        cfg.codedHeight -= 16;
        create[0x15c] = codec == Codec::AVC ? 2 : 1;
        assert(!Stream::negotiate(abi, request, cfg, s));
    }
}

int main() {
    // Only the parameter NALs from the three host-generated regression clips.
    check(Codec::AVC, 1920, 1080, 100, 8,
          {"67640028acd940780227e5c044000003000400000300f03c60c658", "68ef8fcb"});
    check(Codec::HEVC, 1920, 1080, 1, 8,
          {"40010c01ffff016000000300900000030000030078959409",
           "420101016000000300900000030000030078a003c08010e596565924caf0168080000003008000000f04",
           "4401c172b46240"});
    check(Codec::HEVC, 3840, 2160, 2, 10,
          {"40010c01ffff022000000300900000030000030096959409",
           "420101022000000300900000030000030096a001e020021c4d96565924caf0168080000003008000000f04",
           "4401c172b46240"});
    uint8_t zeros[32] = {};
    SequenceBits bits(zeros, sizeof zeros);
    bits.ue();
    assert(!bits.ok());
    uint8_t invalid[] = {0,0,3,4};
    SequenceBits epb(invalid, sizeof invalid);
    epb.read(24);
    assert(!epb.ok());
}
