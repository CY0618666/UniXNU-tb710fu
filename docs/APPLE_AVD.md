# PL210 AppleAVD interoperability notes

Offline only. None of these headers are linked into the running kernel. There is no
AppleAVD service, user client, DMA submission or asynchronous sender here.

## Evidence boundary

Static inspection of the AppleVideoDecoder bundle executable on macOS 27.3
26C5035r, SHA-256
`a1e6841a93ce1c79fc8603972cdf4ac532afc6109893faf66b7d811699108759`.
The call sizes agree between arm64e and arm64e.x1. Locations below refer
to arm64e. No successful AppleAVD driver exchange was captured.

* The selector sizes in AvdWire.h are input sizes and requested reply
  capacities. They do not specify the contents of successful replies.
* Creation at 0x11b8a0 takes a 464-byte request. The first two words
  carry dimensions. The height can be rounded up to 16 at 0x1183a8.
  Do not use it as the visible crop. The copy at 0x1184ac uses the low
  24 bits of word +8. The upper byte also appears at +12. The builder
  at 0x1dd8 includes paths for 1, 2 and 4 byte big-endian NAL lengths.
  Only those paths are modeled. No address at +0x148 is dereferenced.
* The 200-byte creation reply is consumed at 0x11b8cc and 0xe39a8.
  Word +0x40 feeds the decoder constructor, +0x44 feeds parameter 0x22,
  and the region +0x48 through +0xaf is retained by the client. The
  meaning and valid values of these fields are unresolved. A zeroed
  reply cannot be treated as a successful session.
* Unmap echoes the 176-byte map reply before an 8-byte trailer.
  A coded mapping uses ID 0xffffffff. The replay requires a separate
  snapshot bounded by the extent at +32 and a matching descriptor at
  submit +0x10. The two arrays at +0x164 and +0x564 are opaque. Their
  units and any offsets into the sample still need verification.
* The receiver at 0x121d4c checks six arguments. Kind 0 reaches the
  frame path, kind 1 has another handler. Replay assumes arguments 1,
  2 and 3 are sequence, status and slot. It requires the full sequence
  to match in addition to the low four bits. This is a hypothesis.

## Offline checks

Run from the repository root with a host C++17 compiler and assertions enabled.

```sh
set -eu
tmp=$(mktemp -d)
for f in avd_replay avd_wire avd_transfer iris_access_unit iris_picture; do
    clang++ -std=c++17 -Wall -Wextra -Werror -Ipackage/Tb710fuIris/qcom-iris/kernel \
        "scripts/tests/tb710fu_${f}_test.cpp" -o "$tmp/$f"
    "$tmp/$f"
done
```

The caller serializes Transfer, owns memory and supplies verified layouts.
Use a fresh connection after draining callbacks. Never use the opaque token
at map reply +0x98 as authority to access an IOSurface. Replay handles
linear NV12/P010 and success events only. The 16 bindings are a test limit.

Local fixture checks used MP4 parameter sets repacked into synthetic Create
records and synthetic per-sample maps. Host FFmpeg frame hashes matched
60 AVC, 60 HEVC and 240 HEVC Main10 frames. Another 20 host-decoded frames
per clip preserved active rows and padding through simulated completion.
Neither check exercised Safari or Iris hardware.

## Before a device build

Verify creation reply semantics and the plugin's selected codec path.
Establish actual sample boundaries and output ownership, including planes,
synchronization and lifetime. Implement queueing, error delivery, drain,
cancellation and teardown with the receiver registered. Verify the mapping
between reordered Iris output and the client's completion arguments.
Only then test inline Safari playback with hardware counters, seek, end,
tab close, scrolling and sleep/wake. Keep software fallback available.

## PL211 session replay

On the same arm64e build, the check at 0x117b68 reads AVCSupported as a
CFNumber into a 64-bit cache. This does not establish support on Iris.
The H.264 and HEVC ClientPID setters at 0x10498c and 0xef8ac feed the
open type at 0x117eec. It also appears at Create +0x168. This input must
never authorize access to a task or surface.

The constructor at 0xe3654 keeps reply +0x40 separately from the codec
argument. The AVC branch at 0xe3ba4 rejects device types below 13.
Passing this comparison is insufficient to validate a hardware profile.
The test uses 13 only to exercise the boundary. No reply is synthesized
for an actual client.

The direct IOSurface path at 0x118cac passes the ID to 0x11c214 with no
address or extent. The replay accepts only the ordinary direct map shape
from 0xe0e48 and 0xe0bac. It checks the ID, pixel format, two planes,
active dimensions and allocation against a separate lookup result using
the existing VtHost layout. Other mapping variants remain unsupported.

At 0x121c74 the eight outgoing references are zeroed separately from
the 16-byte callback/context pair. The replay checks the pair for
presence only. The frame branch at 0x122480 forwards four arguments.
At 0x116c88 the slot indexes records of size 0xe50. Values 0x13b and
0x13c in the preceding argument trigger special handling at 0x116c90.
Replay rejects those events without freeing the destination. It requires
a known successful completion before teardown and does not implement
error recovery. It cannot post events to a Mach port.

The three host clips passed the same 360 frame hash checks through the
new session parser using synthetic 4x4 output buffers and simulated
events. This checks compressed input and lifecycle only. On the tablet
IORegistry contained AppleVideoToolboxParavirtualizationDriver and no
AppleAVD instance. There is no live capture of Create replies, surface
handoff or a successful callback against which to validate this model.
