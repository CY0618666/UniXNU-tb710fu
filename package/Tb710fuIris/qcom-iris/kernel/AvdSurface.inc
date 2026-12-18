// SPDX-License-Identifier: BSD-2-Clause-Patent
namespace avd26 {
// Only accept surfaces looked up in the owning task. No PID-based
// lookup, imported port fallback or addresses from the AVD message.
IOReturn queueSurface(Queue *q, Bytes command, const CodedBuffer &coded,
                      const SurfaceRecord &surface) {
    Submission frame{};
    if (!q || q->failed || q->draining || !q->owner || current_task() != q->owner ||
        !submission(command, frame) || frame.status || !surface.selectedBy(frame))
        return kIOReturnBadArgument;
    if (q->targets[frame.slot()].memory) return kIOReturnBusy;

    IOUserClient *client = openSurfaceClient(q->owner);
    if (!client) return kIOReturnNotReady;
    IOReturn result = kIOReturnNoMemory;
    auto *data = static_cast<uint8_t *>(IOMallocZero(LockResultBytes));
    if (data) {
        const uint64_t id = surface.surfaceId;
        result = surfaceMethod(client, SurfaceLookup, &id, 1, nullptr, 0, data, LockResultBytes);
        if (result == kIOReturnSuccess) {
            const Bytes lookup{data, LockResultBytes};
            iris::Picture layout{};
            const auto &s = q->session;
            const uint64_t base = word(data) | uint64_t(word(data + 4)) << 32;
            result = kIOReturnBadArgument;
            if (lookupLayout(lookup, surface.surfaceId, s.width, s.height, layout) &&
                base && layout.bytes <= UINT64_MAX - base) {
                IOMemoryDescriptor *memory = IOMemoryDescriptor::withAddressRange(
                    base, layout.bytes, kIODirectionInOut, q->owner);
                result = memory ? queueSample(q, command, coded, surface, lookup, memory) : kIOReturnNoMemory;
                OSSafeReleaseNULL(memory);
            }
        }
        IOFree(data, LockResultBytes);
    }
    if (result == kIOReturnSuccess) {
        q->targets[frame.slot()].surfaceClient = client;
    } else {
        client->clientClose();
        client->release();
    }
    return result;
}
}
