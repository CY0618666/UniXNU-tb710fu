// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "IrisPicture.h"
#include <cassert>
#include <cstring>

int main() {
    uint8_t input[32], out[64], back[32];
    for (unsigned i = 0; i < sizeof input; ++i) input[i] = i;
    memset(out, 0xcc, sizeof out);
    memset(back, 0xdd, sizeof back);
    const iris::Picture nv{32, {0,4,4}, {16,4,2}, false};
    const iris::Picture wide{64, {1,9,3}, {32,10,2}, true};
    assert(iris::copyPicture(3,3,nv,input,wide,out));
    assert(out[0] == 0xcc && out[7] == 0xcc && out[31] == 0xcc);
    assert(out[32] == 0 && out[33] == 16 && out[49] == 23 && out[50] == 0xcc);
    out[32] = 0xc0;
    assert(iris::copyPicture(3,3,wide,out,nv,back));
    for (unsigned y = 0; y < 3; ++y) {
        assert(!memcmp(input + y*4, back + y*4, 3));
        assert(back[y*4+3] == 0xdd);
    }
    assert(!memcmp(input + 16, back + 16, 8));
    assert(iris::copyPicture(4,4,nv,input,nv,back));
    assert(!memcmp(input, back, 24));
    auto bad = nv;
    bad.uv.offset = 8;
    assert(!iris::copyPicture(4,4,nv,input,bad,out));
    bad = nv;
    bad.bytes = 23;
    assert(!bad.fits(4,4));
    bad.uv.stride = 0;
    assert(!bad.fits(4,4));
    assert(!nv.fits(UINT32_MAX,UINT32_MAX));
    assert(!nv.fits(0,4));
    assert(!iris::copyPicture(4,4,nv,input,nv,nullptr));
}
