// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "AvdWire.h"

namespace avd26 {
// Output for the clear, single-view user-parser path only. The plug-in
// fills its own sequence properties after the IOConnect call. Do not
// populate them from a guess about an Apple device.
struct UserParserProfile {
    uint32_t deviceType, parameter22, deviceCount, property10;
    uint64_t instructionEntryBytes;
    uint8_t decoderKind, mode;
};

struct CreateStorage {
    static constexpr unsigned slotSize = 0xe50, slots = 16;
    static constexpr unsigned ringSize = slots * slotSize, auxiliarySize = 252, controlSize = 60;
    uint64_t ringAddress, auxiliaryAddress, controlAddress;

    bool encode(const UserParserProfile &profile, Bytes request, uint8_t *reply, unsigned size,
                uint8_t *control, unsigned capacity) const {
        if (!request.matches(Method::Create) || !reply || size != shape(Method::Create).outputBytes ||
            !control || capacity < controlSize || !profile.deviceType || !profile.deviceCount || !profile.instructionEntryBytes ||
            !ringAddress || !auxiliaryAddress || !controlAddress ||
            ringAddress == auxiliaryAddress || ringAddress == controlAddress ||
            controlAddress == auxiliaryAddress) return false;
        const auto *in = request.data;
        __builtin_memset(reply, 0, size);
        __builtin_memset(control, 0, controlSize);
        auto store = [reply](unsigned offset, auto value) {
            __builtin_memcpy(reply + offset, &value, sizeof value);
        };
        store(0x10, ringAddress);
        store(0x18, auxiliaryAddress);
        store(0x28, controlAddress);
        store(0x38, profile.instructionEntryBytes);
        store(0x40, profile.deviceType);
        store(0x44, profile.parameter22);
        store(0xb4, profile.deviceCount);
        store(0xb8, profile.property10);
        control[0] = profile.decoderKind;
        control[1] = in[0x11c];
        control[2] = 1;
        control[3] = profile.mode;
        __builtin_memcpy(control + 4, in, 8);
        control[16] = in[0x13d] & 1;
        control[17] = word(in + 0x128) != 0;
        return true;
    }
};
}
