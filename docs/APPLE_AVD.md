# AppleAVD interoperability notes

PL214 includes an experimental Iris queue, a board IOUserClient and a
per-connection dispatcher. There is no service binding the client yet.
The running tablet kernel has not been updated. Safari still uses software
decode in the recorded macOS test.

## Evidence boundary

Static inspection of the AppleVideoDecoder bundle executable on macOS 27.3
26C5035r, SHA-256
`a1e6841a93ce1c79fc8603972cdf4ac532afc6109893faf66b7d811699108759`.
The call sizes agree between arm64e and arm64e.x1. Locations below refer
to arm64e. No successful AppleAVD driver exchange was captured. The PL212
and PL213 sections supersede earlier inferences with driver-side evidence.

* The selector sizes in AvdWire.h are input sizes and requested reply
  capacities. They do not specify the contents of successful replies.
* Creation at 0x11b8a0 takes a 464-byte request. The first two words
  carry dimensions. The height can be rounded up to 16 at 0x1183a8.
  Do not use it as the visible crop. The copy at 0x1184ac uses the low
  24 bits of word +8. The upper byte also appears at +12. The builder
  at 0x1dd8 includes paths for 1, 2 and 4 byte big-endian NAL lengths.
  The offline parser takes a snapshot. The dispatcher uses a bounded
  copyin from the owning task at +0x148 for these paths.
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
  to match in addition to the low four bits. PL212 confirmed this ordering.

## Offline checks

Run from the repository root with a host C++17 compiler and assertions enabled.

```sh
set -eu
tmp=$(mktemp -d)
for f in avd_sequence avd_worker avd_mapping avd_create avd_frames avd_replay avd_wire avd_transfer iris_access_unit iris_picture; do
    clang++ -std=c++17 -pthread -Wall -Wextra -Werror -fsanitize=address,undefined \
        -fno-sanitize-recover=all -Ipackage/Tb710fuIris/qcom-iris/kernel \
        "scripts/tests/tb710fu_${f}_test.cpp" -o "$tmp/$f"
    "$tmp/$f"
done
```

The caller serializes Transfer, owns memory and supplies verified layouts.
Use a fresh connection after draining callbacks. Never use the ID
at map reply +0x98 as authority to access an IOSurface. Replay handles
linear NV12/P010 and success events only. The 16 bindings are a test limit.

Local fixture checks used MP4 parameter sets repacked into synthetic Create
records and synthetic per-sample maps. Host FFmpeg frame hashes matched
60 AVC, 60 HEVC and 240 HEVC Main10 frames. Another 20 host-decoded frames
per clip preserved active rows and padding through simulated completion.
Neither check exercised Safari or Iris hardware.

## Before a device build

Verify the provider and the plugin's selected codec path. Check the model
against real clear Create, Map, Submit, callback and Destroy exchanges.
Validate sample boundaries, plane synchronization, failure handling
and reordered output before making the client available.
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

## PL212 driver cross-check and Iris transport

Inspected the matching 26C5035r decompressed kernel collection from the
local UniXNU build cache. Its SHA-256 is
`d1003b5143ffd88439b4d45b6017f587171cfe6855660bed05370a2ea5db9fe9`.
Evidence comes from the AppleAVDUserClient methods in that build and
from the plugin described above. No driver binaries, disassembly or
device data belong in the repository.

### Creation order and field ownership

* setCallback must precede createDecoder. The first takes the callback
  and context from the 16-byte structure. XNU supplies the wake port
  and flags in asyncReference[0] by the time dispatch runs. Receiver
  owns the reference until successful transfer to a queue. Exactly one
  release is due even if creation fails.
* createSharedBuffer and createDecoderHelper_UserParser place three
  task mappings at +0x10, +0x18 and +0x28. Their logical sizes are
  16 x 0xe50, 252 and 60 bytes. The client clears its slot before
  preparing a command. The kernel side retains its mappings to close.
  The queue only accepts the creating task for surface lookup.
* +0x38 is the VP instruction FIFO entry size, +0x40 the device type,
  +0x44 a parser setting, +0xb4 the device count and +0xb8 a flag.
  The FIFO requirement depends on the decoder backend and resolution.
  No Apple device type or synthetic test profile is selected at runtime.
* At 0xe42c4, 0xe42e8 and 0xe4330 the **plugin** passes the reply
  base, +0x48 and +0xb0 to parser queries after the IOConnect call.
  Do not require populated sequence dimensions in raw kernel output.
  ParsedSession checks only the enriched view. Both AVC and HEVC
  reject parsed dimensions below 64. The Iris replay now uses 128x96.
  The profile test's 13 is a branch boundary, not a device selection.
* On the direct IOSurface path allocateKernelMemoryInternal echoes the
  surface ID at +0x98, map type at +0xa8 and memory type at +0xac.
  Treat all other driver internals as opaque. Never export a kernel
  pointer or substitute a user-supplied address for an authorized lookup.
  Mapping IDs alone are insufficient to pin or identify DMA memory.

### Completion and shutdown

processFrameDone uses a six-word normal event. The words are zero,
frame number, sign-extended decode status, frame number modulo 16,
presence of profiling data, and zero. The current sender implements
successful non-profiled frames. It uses finite Mach queueing and returns
a terminal failure on delivery error. The extra event kinds and failure
paths must be resolved before publication. The frame response slot
also carries reference-release lists. setReleaseBufferIndexToResponseBuffer
uses counts at +2/+3 and 32 byte-sized indices per list beginning at +4.

VtHost shares its mediaSink and OUTPUT setup with the experimental queue.
Only an owned capture event can deliver a frame. OUTPUT completion only
frees its input. The queue matches reordering with a nonzero Iris timestamp,
copies after cache synchronization, flushes the destination before sending
and closes the temporary IOSurface client. It never calls a user pointer.
The serialized owner must call pump and join before close. STOP waits
for capture setup, LAST is not requeued, and EOS requires no pending
frames. The five-second progress timeout is an experimental choice.

### Verification limits

The host UniXNU cross compiler produced an arm64e VtHost object using
the board patch series and exported XNU headers. This is neither a
prelinked kernel nor a hardware run. The seven standalone tests above
ran with ASan and UBSan. A local harness exercised the queue with
synthetic IOKit, IOSurface, Iris events and notifications. The compressed
bytes handed off matched host FFmpeg frame hashes for 360 frames after
decoding. These checks cannot verify device coherency or actual callbacks.

## PL213 clear stream dispatch

### Upstream comparison

The [UniXNU video guide](https://unixnu.com/porting/video) uses
VideoToolbox paravirtualization. The [Pad 7 results](https://github.com/Allenwdk/UniXNU-uke/blob/84197ad85a0c9a952d012ae9fafd451cd2c437e1/docs/SAFARI-VIDEO.md)
show 399/399 and 243/243 Safari pictures on iPadOS 27.0.1. That device's
[transport](https://github.com/Allenwdk/UniXNU-uke/blob/84197ad85a0c9a952d012ae9fafd451cd2c437e1/drivers/QcomIris/kernel/VtParavirt.cpp)
uses the same service family as this board. Its GPU cache lifetime fix
addresses a separate problem with video surfaces retained after use.
The [sheng report](https://github.com/UniXNU/UniXNU/blob/e23dc729b35594723b09b7363708b0f14117c479/docs/devices/sheng.md)
and [caihong report](https://github.com/breezeczz/UniXNU-caihong/blob/d6e55af82d1837190fa1b8ce22e22ba328f6c66d/README.md)
do not establish Safari hardware decode on this macOS build.

On TB710FU the existing VT capability check returns true for both codecs.
The WebKit GPU process logged four denials opening the paravirtualization
driver. An earlier VTDecoderXPCService sample shows VCPHEVC. The inline
4K test presented 240 frames with no increase in Iris picture count.
The plugin calls IOServiceMatching for AppleAVD at 0x117e2c, then
IOServiceOpen at 0x117eec. No compatible provider is present. The new
client does not register a service or modify sandbox policy.

### 26C5035r observations and implementation choices

* The nine 40-byte entries at AppleAVDUserClient::sMethods agree with
  the byte counts in AvdWire.h. Selector 7 reports the same device type
  as Create +0x40. Selector 8 registers eight async references. Dump
  and CryptSession are unsupported. The dispatcher rejects scalar
  arguments and out-of-line descriptors for these fixed-size messages.
* AppleAVD::start uses a 64-bit AVCSupported number and a HEVCSupported
  boolean. Neither is a device type. Create +0x11c is the parser mode
  and +0x15c selects AVC or HEVC. Mode 6 and parameter 0x22 equal to
  zero delimit the modeled path. Inspecting the 11 FIFO requirement
  methods showed a 1 MiB normal entry and either 1 or 8 MiB maximum.
  At 0x8d17a3c AVC and HEVC select the larger available pool when
  (coded width times coded height) shifted right by 12 exceeds 2024.
  See 0x8d54a58 and 0x8d5569c for the inputs and Create reply +0x38.
* Direct maps require a task-owned lookup. Two linear planes supply
  offsets, pitches, widths, heights and sizes at +0x34, +0x4c, +0x64,
  +0x70 and +0x7c in the 176-byte reply. Format is at +0x94. Protected
  and compressed layouts are rejected. The clear coded map model echoes
  the owner's VA, matches the entire descriptor at Submit +0x10 and
  snapshots only the used prefix. The coded VA echo, zeroed private
  fields and absence of additional scratch maps need a real exchange.
* The plugin fills release lists at 0xe4be4 and consumes them at
  0x116ff4. Counts at slot +2/+3 cover up to 32 indices at +4/+0x24.
  The ordinary success path leaves these lists alone. The queue retires
  its own retained target after the copy and send. Duplicate maps reuse
  a lookup. The last unmap is busy until the frame completes.
* One worker drains the media ring under a connection lock. Disconnect
  excludes external calls and joins the worker before freeing mappings.
  Decoder queue acquisition failure at 0x8d57fb4 leads to status 0x13b
  and processFrameDone. The plugin handles it at 0x116c90. Applying that
  status to pending frames on terminal Iris queue failures is an
  experimental translation. Stop first, notify in submission order and
  never retry a failed port. Cancellation sends no further completions.

### Validation boundary

The cross compiler produced an arm64e VtHost object with the board
patch series. Nine host tests passed under ASan and UBSan. The worker
test uses simulated IOKit, media and Mach operations with real host
threads. It checks 600 connections across six shutdown paths and
balances 600 port releases. The separate FFmpeg comparison matched
60 AVC, 60 HEVC and 240 HEVC Main10 frames through the updated bindings.

The provider still needs an independently verified parser profile and
visible crop before binding the client. No source established a device
type for Iris. Additional map variants, parser skip statuses, profiling,
real port delivery and Destroy statistics remain unverified. No tablet
kernel build, prelink, flash or Safari hardware result for PL213.

## PL214 parser selection and service prerequisites

### What selects a decoder

On 26C5035r the AppleVideoDecoder bundle lists IOAVDHEVCDecodeCapabilities
as a CMDependencies requirement for **both** avc1 and hvc1. Its AVC
matching info also refers to IOAVDH264DecodeCapabilities. Both factories
are marked paravirtualization aware with rating 400. These are distinct
from the AVCSupported number inspected later inside the AVC plugin.
The plugin calls IOServiceMatching for AppleAVD before IOServiceOpen.
The installed AppleAVD.kext declares an AppleARMIODevice parent and
specific Apple device names. Having this bundle on disk does not provide
an Iris-backed IOService.

Use the read-only preflight on the tablet as the logged-in user.

```sh
python3 scripts/tests/tb710fu_avd_registry.py
```

This version-specific check reads the plugin metadata, IORegistry and
the local process's VideoToolbox decoder list. Exit 2 indicates missing
prerequisites. On the original tablet system there were 35 decoders,
including both Iris paravirtualized IDs, no AppleAVD instance, neither
IOAVD property and neither native AVD decoder ID. Two VTDecoderXPCService
clients were attached to the PV driver. A connection does not prove
that a Safari request selected that decoder. Names can be truncated.
Test in a fresh Safari process and compare the Iris picture delta against
the inline video frame count. Do not infer GPU-process decoder selection
from WebContent restrictions or a standalone player's behavior.

### Profile and memory contracts

* The kernel copies the provider field at +496 to the connection at
  0x8d53984. Both getDeviceType and Create +0x40 read it. The AVC
  >=13 check is insufficient. Following the AVC and HEVC factory
  branches at 0xd6c84 and 0xdb188 through their allocation helpers
  gives the 16 common IDs in parserAvailable. AVC 13 has no constructor
  and both branches for 14 return null. 0x1a routes to Viola in the
  kernel and 0x8bd78 / 0x86c78 in the plugin. Its FIFO limit is 1 MiB.
  This makes it a useful fixture. No Iris silicon identifier or verified
  parser-to-Iris compatibility follows from the constructor switch.
* Open no longer requires a guessed codec, profile or visible crop.
  Create takes a private copy of at most 4096 bytes and reads the
  length-prefixed parameter sets. The sequence reader checks the
  progressive 4:2:0 subset, bit depth, width and aligned height, with
  a zero crop origin. It only parses the needed SPS prefix. It does
  not validate an entire bitstream or support a midstream format change.
* At 0xe0ab0 the parser creates task-local scratch space and asks to
  map ID zero with memory type 1, map type 6 or 7 and equal lengths.
  It reads the VA and size from the reply and deallocates the VA before
  Unmap at 0xe0d98. The dispatcher checks the endpoints in the owning
  task, rejects overlaps and retains only a token for exact release.
  Iris never reads scratch as compressed input. There are 192 separate
  scratch slots with a 64 MiB limit per request. These are experimental
  bounds. Variant flag 0x20, other allocation shapes and non-clear
  requests are not supported.
* The board build defers only the VtParavirt.cpp metaclass initializer.
  Keep AvdClient.inc in that translation unit. Host cross-compilation
  verified that VtHost.o has no global initializer and the board's
  defer_constructor function accepts VtParavirt.o.

Ten host ASan/UBSan tests passed, including the 600-connection worker
test and AVC High, HEVC Main, HEVC Main10 sequence negotiation at all
three NAL length widths. The host FFmpeg comparison matched 360 frames.
None of this exercises a real AppleVideoDecoder session. A provider
still needs to bind an independently validated profile. Do not advertise
the registry properties or a device type based on the test fixture.
