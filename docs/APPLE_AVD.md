# AppleAVD interoperability notes

The board now provides a boot-enabled Iris service and a per-connection
IOUserClient. See [tablet validation](#tablet-validation) for the current
status. Earlier sections record the evidence available at each revision.

## Evidence boundary

Static inspection of the AppleVideoDecoder bundle executable on macOS 27.3
26C5035r, SHA-256
`a1e6841a93ce1c79fc8603972cdf4ac532afc6109893faf66b7d811699108759`.
The call sizes agree between arm64e and arm64e.x1. Locations below refer
to arm64e. The original static analysis had no live trace. The PL212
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

## Tablet validation

These results apply to macOS 27.3 build 26C5035r. PL222 automatically
registers AppleAVD after the PV transport and waits up to 15 seconds for
the board's Metal provider. The normal PV transport remains available.
The service handles clear progressive AVC, HEVC and compatible HEVC still
pictures. Check registration before launching the test app.

```sh
sysctl kern.tb710fu_iris33_avd
python3 scripts/tests/tb710fu_avd_registry.py
sysctl -n hw.tb710fu_iris33_status
```

A value of 1 means registered and 2 means registration is in progress.
Zero means inactive. Negative numbers identify initialization failures.
Use the boot argument `tb710fu-iris33-avd=0` to retain only the standard
PV path at startup. With that argument and a working PV service, the
previous manual command `sudo sysctl kern.tb710fu_iris33_avd=1` remains
available after login. The existing `vt-paravirt=0` disables automatic
registration of both transports.

* PL215 published `Tb710fuIrisAVD` with parser ABI 26, a 1 MiB FIFO and
  one device. The IORegistry dictionaries were present under IOResources
  but neither had a render ID. PL216 attaches the service to the board's
  NativeAdrenoMetal accelerator. Both keys then returned one render ID.
  On this system the Python process still enumerated 35 decoders with
  no native AVD ID (exit 2), even when the Safari session reached the
  native AppleVideoDecoder plugin. This is a process-specific check.
* A direct PL216 client using the tablet's real IOSurfaces, Iris queue
  and Mach callbacks completed 60 AVC, 60 HEVC and 240 Main10 frames.
  Safari failed the first pool map with `0xe00002c7`. The plugin sets a
  boolean at request offset 41 for reference surfaces. PL217 accepts
  both values and retains the map flags for exact duplicate matching.
* PL217 reached the first pool lookup in WebKit.GPU but direct lookup
  returned `0xe00002e2`. In VTDecoderXPCService, inline HEVC delivered
  seven or eight pictures before a repeated lookup returned
  `0xe00002c2`. In a separate 120-lookup test, two direct lookups
  succeeded and the other 118 succeeded through a Mach send right.
* PL218 and PL219 reuse the PV import operation for these two cases.
  Only the calling task's existing IOSurface client can supply a send
  right. The importer drops the temporary right on success or failure.
  The returned ID, protection, compression, plane extents and strides
  must still pass validation. A submit must match a live coded mapping
  and destination in the same connection.
* The HEVC Main10 plugin requested linear `p420`. A 3840 by 2160
  CoreVideo buffer had two 5120-byte strides. A pixel transfer from
  `x420` confirmed three consecutive 10-bit components per little-endian
  32-bit word. PL219 packs both luma and interleaved chroma, clearing
  unused bits at the end of each active row.
* On PL219, both 60-picture 1080p clips ended with 61 pictures through
  Iris. The plugin sent Unmap after Destroy, resulting in 168 errors for
  AVC and 122 for HEVC. PL220 discards the actual mappings at teardown
  and retains descriptors to match late releases. The same clips then
  completed without errors. The 240-picture Main10 test still delivered
  only 56 and 103 pictures in two runs.
* PL221 allows up to three workers to copy large captures in parallel.
  The decoder retires the copies in order and waits for workers on
  shutdown. A direct client delivered 12 HEVC pictures with repeated
  surface registration and 60 Main10 pictures. Both drained and closed
  with no bad callbacks.

### PL221 Safari playback

The tablet built kernel revision `79d770a` locally. The two B-slot
readbacks matched the signed images and the running kernel reported
UUID `4F69ED4F-114A-3A85-8D61-523954634486`. Safari opened a loopback
HTML video page. The AppleVideoDecoder logs identified the native plugin
and the Iris counters measured input, decoded pictures and delivery.

The first AVC run overlapped two additional media closes during startup
and failed the isolation check. The repeat and the HEVC run each completed
60 pictures plus one additional picture, with distinct pixel samples.
Between the AVC runs, VTDecoderXPCService also attempted a 512 by 512
HEVC tile session. Create and subsequent cleanup failed. The two errors
remained in the cumulative AVD counter on PL221. See the PL222 notes below.

Each foreground run below played an eight-second, 240-picture, 30 fps
clip to the end. Input, Iris output and AVD delivery each increased by
241 across two sessions. Two opens matched two closes and there were
no new AVD errors, media ioctl errors or video faults. The extra picture
is consistent with a separate one-picture session previously observed
at the end of the clip. It does not count as a displayed frame.

| Clip | Scroll | Distinct canvas samples | Last presentedFrames | Scroll p95 / max (ms) |
| --- | --- | ---: | ---: | ---: |
| AVC 1080p | yes | 14 | 149 | 12 / 303 |
| HEVC 1080p | yes | 12 | 151 | 11 / 307 |
| Main10 2160p | no | 14 | 173 | — |
| AVC 1080p | yes | disabled | 240 | 8 / 52 |
| HEVC 1080p | yes | disabled | 240 | 9 / 42 |
| Main10 2160p | no | disabled | 240 | — |
| Main10 2160p | yes | disabled | 231 | 15 / 120 |

A separate Main10 timing run lost foreground visibility and reported
255 pictures in three sessions. It failed the test and was repeated.
Reading pixels every tenth callback adds substantial work. Compare
timings with readbacks disabled. Safari frequently reported zero for
both counters in getVideoPlaybackQuality(). Use the last
requestVideoFrameCallback presentedFrames value as a compositor metric.
It cannot establish what the panel displayed. Scroll intervals here
measure requestAnimationFrame during scripted scrolling. Long intervals
remain, especially during 4K playback.

In separate 1080p runs, the page sought to 5 seconds after the first
second and back to 2 seconds after passing 6 seconds. Both clips returned
to the requested interval and reached the end. AVC delivered 291 pictures
and HEVC delivered 276, matching input and Iris output with no new errors.
After closing the test tabs the system-wide media totals were 38 opens,
38 closes and zero ioctl errors. No freeze occurred during this test.
Long-term stability, protected media and playback on arbitrary sites
remain unverified.

### PL222 HEVC still pictures and capture copies

The 512 by 512 failure reproduced in ImageIO with a Main Still Picture
SPS (profile 3). The plugin called Destroy after the failed Create. The
driver now negotiates the Main path for single-layer profile 3 streams
that explicitly signal Main compatibility. It retains all parameter-set
bytes for Iris and still checks bit depth, chroma, level and dimensions.
Destroy following a rejected Create releases the registered callback
once. The original failure remains visible in the counters.

Create byte `+0x158` selects tile mode. A tile submit snapshots the
byte column and luma row from the shared slot at `+0xe38`. A nonzero
origin requires a linear 8-bit canvas with an aligned byte column, even
row, sufficient logical dimensions and validated strides and extents.
The driver rejects concurrent writes to the same destination. Packed
and wide 10-bit pictures require a separate surface per tile.

For Main10 capture, the CPU packs twelve P010 components into two
64-bit words. Large wired allocations on this arm64 board use XNU's
cache maintenance over the mapped kernel range before reading the VPU
output and after writing the IOSurface. The capture stays queued to the
copy worker until it completes. Delivery remains ordered.

To repeat the still-image test, stop other video playback, compile on
the tablet and run one local file at a time. Pass the expected hardware
delivery count. In these two ImageIO runs the plugin submitted twice
per tile in one session. Other inputs may have different counts.

```sh
clang -fobjc-arc -O2 scripts/tests/tb710fu_heic_tiles.m -o /tmp/tb710fu-tiles \
    -framework Foundation -framework ImageIO -framework CoreGraphics
/tmp/tb710fu-tiles "/Library/User Pictures/Flowers/Whiterose.heic" 2
/tmp/tb710fu-tiles "/System/Library/Desktop Pictures/iMac Blue.heic" 72
```

Compare the premultiplied RGBA SHA-256 with the same source on the reference
path. The RGBX digest separately masks the fourth byte. The hardware verdict checks
the system-wide session, picture and error counters separately.

### PL223 sequence negotiation

The `unsupported` and `invalid` counters distinguish a feature outside
the supported decoder range from an invalid Create configuration.
Both contribute to `err`. The last parsed profile on rejection is in
`rejected_profile`. Zero can mean parsing stopped before the profile.
The profile alone cannot prove the chroma format or identify the client.
The plugin can also log an initialization failure for a rejected codec.

To reproduce an auxiliary alpha request, compile the ImageIO tool above
with ARC and create a new file once. Keep the file across both runs.

```sh
/tmp/tb710fu-tiles --make-alpha ./alpha.heic
shasum -a 256 ./alpha.heic
/tmp/tb710fu-tiles ./alpha.heic 2
```

The PL222 fixture contains a Main color image and a separate profile 4
alpha image. Two hardware deliveries can cover the color image alone.
Compare the premultiplied RGBA digest, the hardware verdict and the
counter deltas. A correctly rendered image can include software fallback.

### Repeat the Safari test

Use Python 3.13 and a local, clear, moving MP4 of known length below
25 seconds. Stop other playback, keep the test tab visible and run one
clip at a time. For example, for a 60-picture clip run

```sh
python3.13 scripts/tests/tb710fu_safari_inline.py /path/to/clip.mp4 60
python3.13 scripts/tests/tb710fu_safari_inline.py /path/to/eight-seconds.mp4 240 --scroll --timing-only
```

The script serves only that clip and its inline video page on loopback.
It checks the ended event, distinct canvas samples and the change in
kernel counters through teardown. It expects exactly one new session and the requested
number of decoded pictures. It checks balanced
opens and closes, matching counts for input, AVD delivery and Iris output,
and zero new AVD or media ioctl errors. The counters are system-wide and cumulative.
An open client or a hardware capability flag alone cannot verify playback.
Run with pixel checks first. The optional `--timing-only` flag skips
canvas validation. The pass flag measures the decode and lifecycle checks
above. Inspect presentation and scroll metrics separately.

In `iris33-avd`, `map_fault` retains the last failure stage. Values 1
and 2 indicate an unsupported coded or surface request, 3 a direct
lookup, 4 layout, 5 missing owner client, 6 export and 7 import.
`submit_fault` values 1 through 4 denote command shape, plugin status,
sample length and sequence. Values 5 through 9 denote missing destination,
missing coded mapping, selection mismatch, busy queue and other submission
failure. These values persist after subsequent successes.

### PL226 Safari Today alignment panic

The reproducer is a fresh Safari window with only the China iPhone Today
page at `https://apps.apple.com/cn/iphone/today`. Reload in the same tab,
then navigate to a blank page and quit. Retain raw CDC bytes. Duplicate
serial characters can hide panic lines from a text filter.

With PL225, software decoding and PV registration alone had zero Iris
output on this page. Enabling AppleAVD reproduced a kernel alignment abort
on reload. PC in memcpy stored a pair at x3 + 32, where x3 was the end of
an 886-byte active row minus 64. The resulting address ended in 0x556.
The return site matched the same-format row copy in IrisPicture.h.
PL226 uses aligned multiples of 64 for bulk copies and byte accesses for
the remainder. Padding stays untouched.

Tablet build 0c7185f booted with UUID E8499C38-1432-3443-A99B-722291B114A3
and both transports active. Three page loads on 26C5035r delivered all
1,459 AVD submissions across 27 creates. The system-wide unsupported
counter increased once during the first interval. After quit, media opens
and closes were both 30 with zero live buffers and no media ioctl errors.
The 896 by 672 capture with stride 896 appeared in CDC again.

Both 4K scroll runs saw 240 of 240 page frames. The first failed the
strict counter check with four creates and 243 deliveries. The second
passed with two creates and 241 deliveries. Both had 9 ms p95 animation
intervals and maxima of 32 and 29 ms respectively. No changes were made
to the acceptance criteria. Profile 4 alpha remains unsupported.

### PL228 session isolation and alpha verification

On 26C5035r the inline test used to call `load()` after removing the
video source. In six PL226 trials with a 240-frame HEVC clip (three
with controls, three without), the first session closed after 240
outputs and another delivered one picture. Delaying cleanup by three
seconds delayed the second creation until 3.13 and 3.19 seconds after
close. Omitting the explicit load yielded exactly 240 pictures in one
session in both trials. The earlier four-session observation has not
been reproduced in isolation. Keep all increments in the report.

The PL224 direct monochrome test used the original auxiliary HEVC
parameter sets and sample from a 512 by 512 ImageIO fixture. The client
created a session, mapped six destinations and queued one sample. Iris
returned HFI_ERROR_STREAM_UNSUPPORTED (0x04000008) with zero pictures.
PL228 retains software fallback for this auxiliary item.

Run `/tmp/tb710fu-tiles ./alpha.heic 4` for the combined check. The
PL228 fixture SHA-256 was
`9896285c3069a4285b8a17f088fa41f0e92b1800614d9ea46a555150eae9673d`.
The premultiplied RGBA SHA-256 matched PL223 at
`eb9fe47ca7d6bc0fb2c2e652d77eee338dceffefc1dffa2ee1657ede892d8e6d`.
Only two color pictures reached the output counter. The full hardware
test failed. The 2-picture and 72-picture system HEIC tests passed and
matched their earlier digests.

PL228 kernel 4be7652 booted with UUID D71C2356-0097-3B3A-9EF7-13FBC298C475.
Only frame copy workers use BASEPRI_USER_INITIATED. Firmware events and
delivery retain their existing priorities. On the paired 8-second tests
with no explicit load, PL226 maximum callback gaps were 39 and 38 ms.
PL228 measured 27, 36 and 32 ms. These small samples do not establish a
guaranteed improvement. Startup load and page work still matter.

Across 15 scroll runs at 3840 by 2160, each clip opened and closed one
session. All 5,520 coded pictures reached AVD delivery. The 8-second
runs reported 236 to 240 presented frames and the 16-second runs reported
478 to 480. Three alternating 16-second trials with native controls had
maximum animation callback gaps of 23, 43 and 41 ms. Omitting controls
in the comparison pages gave 27, 27 and 25 ms. The default test retains
native controls. The script records the first 32 gaps over 25 ms as
[media time in ms, callback gap in ms, vertical scroll offset in CSS
pixels]. The two gaps above 40 ms at 3.375 and 3.468 seconds warrant
further compositor tracing. Their cause remains unconfirmed.

### PL229 control timing and session lifetime

On PL228, move only the auto-hide delay on the test video. With default
controls, three of four 16-second Main10 runs had a 27 to 35 ms animation
callback gap at 3468 to 3479 ms of media time. At an 8000 ms delay the
two gaps moved to 7509 and 7510 ms (43 and 32 ms). Both 30000 ms trials
had no gaps over 25 ms after the first second. With controls omitted,
a separate 39 ms gap occurred at 11273 ms. Controls explain one cluster,
but there are other sources of long frames. WebKit references are the
[auto-hide timer](https://github.com/WebKit/WebKit/blob/main/Source/WebCore/Modules/modern-media-controls/controls/auto-hide-controller.js),
[per-element setting](https://github.com/WebKit/WebKit/blob/main/Source/WebCore/Modules/modern-media-controls/media/media-controller.js)
and [opacity transition](https://github.com/WebKit/WebKit/blob/main/Source/WebCore/Modules/modern-media-controls/controls/media-controls.css).
These upstream files help interpret timing. The installed Safari revision
may differ.

Run from scripts/tests on the logged-in tablet with a single-track
3840x2160 HEVC Main10 clip at 30 fps. Use a 16-second clip for this test.

~~~sh
clang -O2 -Wno-deprecated-declarations tb710fu_safari_cadence.c -framework CoreVideo -o /tmp/cadence
/tmp/cadence > /tmp/ticks.us &
link_pid=$!
sleep 4
python3 tb710fu_safari_inline.py clip.mp4 480 --timing-only --scroll --close-tab
wait "$link_pid"
~~~

Repeat separately with --hide-ms 8000 and --hide-ms 30000. The default
preserves Safari controls. Use --heartbeat only in separate trials to
compare 8 ms JS timer intervals with animation intervals. Scroll pause
tuples now append Date.now() in ms. Compare nearby display callback
timestamps after converting microseconds to ms. Verify that both endpoints
are covered. Display link callback cadence cannot establish which surfaces
were composited or presented. A passing decoder count alone does not
establish smooth scrolling.

Batch-closing 14 completed PL228 test tabs after recording their results
added 19 creates and 9 capture allocation failures. The optional --close-tab
requires Safari Automation permission and matches only this run's unique
loopback URL. It waits three more seconds after closure before sampling.
Counters are system-wide. The new cumulative ioc_errors field counts
repeated errors that leave the same last ioc_err code. On older kernels
the last-code comparison can miss repeated errors.

Tablet build ea442b7 booted as 06FB59D5-15AB-3FFC-882F-B209E97537F4
on 26C5035r with vt_paravirt=2 and tb710fu_iris33_avd=1. PL229 batches
four P010 packs per loop and prefetches only within the active row.
In two paired 4K user-space benchmarks the median fell from 3.521 to
2.863 ms and from 3.327 to 2.883 ms. These timings used ordinary RAM.
They do not measure the kernel's device mapping or Safari presentation.

With the separate JS timer running, the default controls produced
29 and 28 ms animation intervals at media times 3545 and 3574 ms.
At an 8000 ms delay there was a 27 ms interval at 7475 ms. No JS timer
gap over 25 ms coincided with those three gaps. Local display callback
intervals stayed below 8 ms. Both trials submitted and delivered all
480 pictures. A different 29 ms interval at 2398 ms overlapped a 28 ms
timer gap. The measurements do not distinguish a late WebKit layer
transaction from downstream compositor backpressure.

The first iMac Blue run delivered 72 pictures with three system-wide
AVD errors during login activity. A repeat passed with zero errors.
Whiterose passed. Both matched the previous RGBA digests. Even passing
runs logged VTMTSComputeFunction mismatched bitcast width twice per
picture in NativeMetal. With NM_AIR_FORCE_FP16=1 scoped to one Whiterose
process, two compute dispatches succeeded but the RGBA digest changed.
Do not infer pixel equivalence or a Safari cause from a successful
dispatch. The SM8650 [vendor profile menu](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8650/blob/oneplus/sm8650_v_15.0.0_oneplus12/vendor/qcom/opensource/video-driver/driver/vidc/src/msm_vidc_control.c#L50-L56)
does not list Range Extensions. The direct firmware rejection remains
the stronger evidence for this particular monochrome fixture.

The FP16 comparison populated one persistent AIR cache entry. A new
process without the override returned the same changed digest. After
isolating only that new entry, Whiterose again matched the earlier
digest and the compiler diagnostic returned. Isolate caches in future
compiler comparisons. Two separate alpha runs at default settings
matched the PL228 RGBA digest but delivered only two of four pictures.
Keep the auxiliary fallback and report both hardware checks as failed.

On PL229 each short H.264, HEVC Main and Main10 pixel check produced
60 deliveries, changing canvas samples and a single open/close pair.
The synchronous canvas reads caused large pauses. Exclude those runs
from timing comparisons. One 16-second trial with the delay set to
8000 ms submitted and delivered only 446 of 480 while the system was
busy. It failed. A later trial with the same delay delivered all 480
with a maximum gap of 24 ms. Do not discard the earlier failure.

In 11 Main10 scroll timing runs (including delay and timer controls),
10 passed the exact frame-count check. All 11 created one session each
with matching closes and no new media ioctl errors. The last two default
runs after cache isolation both reported 480 presented, 480 delivered,
8 ms p95, and one gap over 25 ms each (27 and 26 ms, both near 2.4 s).
Earlier default runs included a startup gap up to 163 ms. These results
do not demonstrate a complete fix for scroll stalls or batch teardown.

### PL230 VideoToolbox color conversion and PL227 radio integration

Tablet build d6814b2 booted with UUID A762CBA2-7DCB-38E5-85FD-BB40FD7CEE18.
The installed NativeMetal executable and Wi-Fi daemon matched their build
hashes. Patch 0020 uses the declared half storage width when bitcasting
promoted SSA values, including four half lanes packed into two words.
The AIR cache revision changes and explicit FP16 uses a separate key.
The default VTMTSComputeFunction path submitted compute work for
Whiterose, the alpha ramp and iMac Blue. Their logs had no mismatched
bitcast errors. The 72-picture test passed twice with matching digests.
RGB digests differ from PL229, which had fallen back after compiler
errors. There is no exact reference comparison for the large image.

Run the HEIC test with `--check-alpha ramp.heic` on the PL228 fixture.
It compares the premultiplied output with the generated ramp. Exit 3
indicates errors over 4 RGB levels or 1 alpha level. These tolerances
apply to this lossy fixture only. PL230 measured maxima of 3 and 1.
Exit 1 still reports incomplete hardware coverage. Only two of the
four pictures reached Iris. Profile 4 remains on software fallback.

The first boot froze after Whiterose and before the alpha test had
recorded output. No new panic report identified the cause. After a
manual restart the alpha test completed at login and on the desktop.
H.264, Main and Main10 short pixel checks delivered all 60 pictures
each. Six separate Safari scroll trials with native controls delivered
2880 of 2880 coded pictures. The page reported 2870 presented pictures.
All trials closed their single session with no new ioctl error. Animation
interval p95 was 8 to 9 ms. The worst gap was 139 ms during startup,
and a 38 ms gap remained at 3559 ms. The final trial measured 8 ms p95
and 29 ms maximum. The freeze and intermittent stalls remain unresolved.
See [Wi-Fi integration](WIFI_WCN7850.md) for the paired radio changes.
