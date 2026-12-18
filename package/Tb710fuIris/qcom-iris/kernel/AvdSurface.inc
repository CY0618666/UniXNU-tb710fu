// SPDX-License-Identifier: BSD-2-Clause-Patent
namespace avd26 {
// One lookup per mapped surface. Keep the client's handle until the
// final matching Unmap, but only prepare the memory for a capture copy.
struct Binding {
    Mapping map;
    IOUserClient *client = nullptr;
    uint8_t *lookup = nullptr;
    IOMemoryDescriptor *memory = nullptr;

    void clear() {
        OSSafeReleaseNULL(memory);
        if (client) {
            client->clientClose();
            OSSafeReleaseNULL(client);
        }
        if (lookup) {
            IOFree(lookup, LockResultBytes);
            lookup = nullptr;
        }
        map = {};
    }

    IOReturn install(Queue *q, Bytes request) {
        if (!q || current_task() != q->owner || map.refs || !request.matches(Method::Map))
            return kIOReturnBadArgument;
        if (!directSurface(request)) return map.coded(request) ? kIOReturnSuccess : kIOReturnUnsupported;
        const uint64_t id = word(request.data);
        client = openSurfaceClient(q->owner);
        if (!client) return kIOReturnNotReady;
        lookup = static_cast<uint8_t *>(IOMallocZero(LockResultBytes));
        auto refuse = [this](IOReturn error) { clear(); return error; };
        if (!lookup) return refuse(kIOReturnNoMemory);
        auto result = surfaceMethod(client, SurfaceLookup, &id, 1, nullptr, 0, lookup, LockResultBytes);
        if (result) return refuse(result);
        const auto &s = q->session;
        if (!map.surface(request, {lookup, LockResultBytes}, s.width, s.height))
            return refuse(kIOReturnUnsupported);
        const auto base = wideWord(lookup), length = wideWord(lookup + 0x20);
        if (!base || length > UINT64_MAX - base) return refuse(kIOReturnBadArgument);
        memory = IOMemoryDescriptor::withAddressRange(base, length, kIODirectionInOut, q->owner);
        return memory ? kIOReturnSuccess : refuse(kIOReturnNoMemory);
    }

    IOReturn submit(Queue *q, Bytes command, const CodedBuffer &coded) {
        SurfaceRecord surface;
        if (!memory || !lookup || !map.refs ||
            !surface.bind({map.request, sizeof map.request}, map.descriptor()))
            return kIOReturnNotReady;
        return queueSample(q, command, coded, surface, {lookup, LockResultBytes}, memory);
    }
};
}
