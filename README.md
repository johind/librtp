# librtp

A small C17 library that parses and writes RTP packets (RFC 3550) from C, C++, and Swift. It is made
for applications that already have their own sockets, threads, and timing. Each call handles one
packet in memory you provide. It never allocates, keeps no state, and does no I/O, so there is
nothing to set up or lock.

```text
   ┌──────────────┬────────────┬──────────────────┬─────────────┬────────────┐
   │ fixed header │ CSRC list  │ header extension │ payload     │ padding    │
   │ 12 bytes     │ 0-15 × 4 B │ optional         │ yours       │ optional   │
   └──────────────┴────────────┴──────────────────┴─────────────┴────────────┘
```

librtp handles everything around the payload and treats the payload itself as plain bytes, so it
works with any codec or payload format. Sockets, reordering, jitter buffering, RTCP, SRTP, and SDP
stay in your application.

For a complete sender and receiver, see
[jpegxs-stream-example](https://github.com/johind/jpegxs-stream-example), which streams JPEG XS
video up to 2160p50. librtp writes and parses its packets, and
[libjxsv](https://github.com/johind/libjxsv) handles the JPEG XS payload inside them.

## Installation

librtp is `src/rtp.c` and `include/rtp/rtp.h`, and needs only the C standard library. Building it
takes a C17 compiler, but your own code can stay on C99 or C++11.

With CMake 3.21 or newer:

```cmake
include(FetchContent)
FetchContent_Declare(librtp GIT_REPOSITORY https://github.com/johind/librtp.git GIT_TAG v0.2.0)
FetchContent_MakeAvailable(librtp)
target_link_libraries(your_app PRIVATE rtp::rtp)
```

After `cmake --install`, `find_package(rtp 0.2 CONFIG REQUIRED)` provides the same target.

With Swift Package Manager, from Swift 6.0 on:

```swift
dependencies: [
    .package(url: "https://github.com/johind/librtp.git", .upToNextMinor(from: "0.2.0"))
],
targets: [
    .executableTarget(name: "YourApp", dependencies: [.product(name: "CRTP", package: "librtp")])
]
```

Then `import CRTP` and call the same functions as in C.

## Parsing

```c
#include <rtp/rtp.h>

rtp_packet_view view;
if (rtp_packet_parse(datagram, datagram_size, &view) == RTP_STATUS_OK)
{
    handle_payload(view.sequence_number, view.timestamp, view.marker,
                   view.payload, view.payload_size);
}
```

Nothing is copied: the view points into `datagram`, so keep that buffer alive while you use it.

Datagrams can come straight from the network, because every length is checked before it is used.
Decrypt SRTP first, and compare the SSRC and payload type with the ones you expect.

If RTCP shares the port, separate it before you parse: a second byte of 192-223 means RTCP, as long
as your RTP payload types stay out of 64-95 (RFC 5761 §4). `rtp_packet_parse` refuses only payload
types 72-76, which the basic RTCP packets look like, so newer ones, such as RFC 4585 feedback, can
pass as RTP.

## Writing

```c
rtp_header header = {
    .payload_type = 96,
    .marker = last_packet_of_frame,
    .sequence_number = sequence_number++,
    .timestamp = timestamp,
    .ssrc = ssrc,
};
uint8_t datagram[1500];
size_t written;
if (rtp_packet_write(&header, payload, payload_size, datagram, sizeof(datagram), &written) ==
    RTP_STATUS_OK)
{
    send(socket, datagram, written, 0);
}
```

To skip the payload copy at high bitrates, write only the header and let the socket gather the two:

```c
uint8_t bytes[RTP_FIXED_HEADER_SIZE];
size_t header_size;
if (rtp_header_write(&header, bytes, sizeof(bytes), &header_size) == RTP_STATUS_OK)
{
    struct iovec parts[] = {{bytes, header_size}, {payload, payload_size}};
    writev(socket, parts, 2);
}
```

To find out how much payload fits in a datagram, ask `rtp_header_size` how long the header will be.
It needs the ID and size of each extension element, but not its data yet.

## Extensions

Read RFC 8285 elements from a parsed packet:

```c
rtp_extension_element element;
size_t cursor = 0;
while (rtp_packet_view_next_element(&view, &cursor, &element) == RTP_STATUS_OK)
{
    handle_element(element.id, element.data, element.size);
}
```

The loop also ends at a malformed element or an unsupported extension profile. To tell these apart
from the normal end, check that the last status was `RTP_STATUS_NO_MORE_ELEMENTS`.

To write elements, put them in the header:

```c
const rtp_extension_element elements[] = {{1, timecode, sizeof(timecode)}};

header.extension_present = 1;
header.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
header.extension_elements = elements;
header.extension_element_count = 1;
```

Use `RTP_EXTENSION_PROFILE_ONE_BYTE` when every ID is 1-14 and every element holds 1-16 bytes, and
`RTP_EXTENSION_PROFILE_TWO_BYTE` otherwise. For any other profile, or when a relay forwards an
extension unchanged, set `extension_data` and `extension_size` instead.

## Reference

[`include/rtp/rtp.h`](include/rtp/rtp.h) documents every function, field, and status, including
`rtp_packet_view_csrc` for reading the CSRC list. A function that returns an error leaves its
outputs unchanged.

## Standards

| Covers | Standard |
| --- | --- |
| Header, CSRC list, extension, and padding | RFC 3550 §5.1, §5.3.1 |
| Reserved payload types 72-76 | RFC 3551 §6, RFC 5761 §4 |
| One-byte and two-byte extension elements | RFC 8285 §4 |
| Reading cryptex extension profiles | RFC 9335 §5 |

## Testing

```sh
make check
```

This runs the unit tests, clang-format, and clang-tidy; `make test` runs only the tests. With
`ffmpeg` and `tshark` installed, both also test librtp against FFmpeg and Wireshark. CI covers
Linux, macOS, and Windows, with sanitizers and a fuzzer. [AGENTS.md](AGENTS.md) covers contributing.

## Status

Version 0.2. The API may change before 1.0; the [changelog](CHANGELOG.md) lists each change.
Developed with AI assistance. Licensed under the [Apache License 2.0](LICENSE).
