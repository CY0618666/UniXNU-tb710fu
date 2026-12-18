// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "AvdReplay.h"
#include <cassert>
#include <cstring>
using namespace avd26;

int main() {
    Replay r;
    uint8_t create[464] = {4,0,0,0,16,0,0,0,6,0,0,4,4}, reply[200] = {};
    uint8_t params[] = {0,0,0,2,0x67,1};
    auto open = [&] { return r.create({create,464},{reply,200},{params,6},Codec::AVC,4); };
    reply[0x40] = 12;
    assert(!open());
    reply[0x40] = 13;
    reply[0x44] = 7;
    CreateReply fields{};
    assert(!CreateReply::read({reply,199}, fields));
    assert(CreateReply::read({reply,200}, fields) && fields.parameter22 == 7);
    assert(!r.create({create,464},{reply,200},{params,6},Codec::AVC,17));
    assert(open() && !open());

    uint8_t map[48] = {7}, desc[184] = {}, dst[24] = {}, pixels[24] = {17};
    map[8] = map[40] = 1;
    map[20] = 3;
    desc[0x98] = 9;
    iris::Picture nv{24,{0,4,4},{16,4,2},false};
    uint8_t lookup[0xc68] = {};
    lookup[0x18] = 7;
    lookup[0x20] = 24;
    lookup[0x58] = 2;
    lookup[0x88] = lookup[0x90] = lookup[0xa8] = lookup[0x140] = 4;
    lookup[0x120] = lookup[0x128] = 2;
    lookup[0x138] = 16;
    auto bind = [&] { return r.map({map,48},{desc,176},7,{lookup,sizeof lookup},dst,24); };
    assert(!bind());
    memcpy(lookup+0x48,"v024",4); // little-endian 420v
    lookup[0x18] = 8;
    assert(!bind());
    lookup[0x18] = 7;
    lookup[0x138] = 15;
    assert(!bind());
    lookup[0x138] = 16;
    lookup[0x120] = 1;
    assert(!bind());
    lookup[0x120] = 2;
    map[28] = 1;
    assert(!bind());
    map[28] = 0;
    assert(bind() && !bind());

    uint8_t codedMap[48] = {255,255,255,255}, codedDesc[176] = {23};
    uint8_t sample[] = {0,0,0,2,0x65,4}, out[12] = {}, cmd[2888] = {};
    codedMap[32] = 6;
    CodedBuffer coded;
    assert(coded.bind({codedMap,48},{codedDesc,176},{sample,6}));
    memcpy(cmd+16,codedDesc,176);
    cmd[0x160] = 6;
    cmd[0x128] = cmd[0x154] = 9;
    cmd[0x12c] = 17;
    uint32_t n = 0;
    auto submit = [&](unsigned limit) { return r.submit({cmd,2888},coded,out,limit,n); };
    assert(!submit(12));
    uint8_t receiver[16] = {1};
    uint64_t refs[8] = {};
    assert(!r.receiver({receiver,16},refs,8));
    receiver[8] = 1;
    refs[7] = 1;
    assert(!r.receiver({receiver,16},refs,8));
    refs[7] = 0;
    assert(r.receiver({receiver,16},refs,8) && !r.receiver({receiver,16},refs,8));
    assert(!submit(11) && !n);
    assert(submit(12) && n == 12 && out[4] == 0x67 && out[10] == 0x65);
    uint64_t args[] = {0,17,0,1,0,0};
    auto finish = [&] { return r.receive(0,args,6,nv,pixels,sizeof pixels); };
    assert(finish() && dst[0] == 17 && !finish());
    cmd[0x12c] = 33;
    assert(submit(6) && n == 6 && out[4] == 0x65);
    r.drain();
    uint8_t zero[4] = {};
    assert(!r.destroy({zero,4}) && !r.unmap({desc,184}) && !finish());
    args[1] = 33;
    args[2] = 0x13b;
    assert(!finish());
    args[2] = 0;
    assert(finish() && !submit(12) && r.unmap({desc,184}));
    assert(r.destroy({zero,4}) && !finish() && !open());
}
