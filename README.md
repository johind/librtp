# librtp

A small C17 library that parses and writes RTP packets (RFC 3550). One call handles one packet: it
never allocates, keeps no state, and does no I/O, so it fits any socket code or thread model.

```text
   ┌──────────────┬────────────┬──────────────────┬─────────────┬────────────┐
   │ fixed header │ CSRC list  │ header extension │ payload     │ padding    │
   │ 12 bytes     │ 0-15 × 4 B │ optional         │ yours       │ optional   │
   └──────────────┴────────────┴──────────────────┴─────────────┴────────────┘
```

Sockets, reordering, jitter buffering, RTCP, SRTP, and SDP stay in your application.

To see it carry real video, look at
[jpegxs-stream-example](https://github.com/johind/jpegxs-stream-example), which streams JPEG XS up to
2160p50 with librtp and [libjxsv](https://github.com/johind/libjxsv).

## Add it to your project

You need a C17 compiler to build librtp. Its header works from C99 and C++11 on.

With CMake 3.21 or newer:

```cmake
include(FetchContent)
FetchContent_Declare(librtp GIT_REPOSITORY https://github.com/johind/librtp.git GIT_TAG v0.2.0)
FetchContent_MakeAvailable(librtp)
target_link_libraries(your_app PRIVATE rtp::rtp)
```

After `cmake --install`, `find_package(rtp 0.2 CONFIG REQUIRED)` provides the same target. With
Swift Package Manager, depend on this repository and import `CRTP`.

## Parse a packet

```c
#include <rtp/rtp.h>

rtp_packet_view view;
if (rtp_packet_parse(datagram, datagram_size, &view) == RTP_STATUS_OK)
{
    handle_payload(view.sequence_number, view.timestamp, view.marker,
                   view.payload, view.payload_size);
}
```

The view points into `datagram`, so keep that buffer alive while you use it.

librtp checks the packet's structure. Whether you expected its payload type and SSRC is for you to
decide. Decrypt SRTP first.

If RTCP shares the port, sort it out before you parse: a datagram whose second byte is 192-223 is
RTCP, as long as your RTP payload types stay out of 64-95 (RFC 5761 §4). `rtp_packet_parse` refuses
only payload types 72-76, which SR, RR, SDES, BYE, and APP look like, with
`RTP_STATUS_RESERVED_PAYLOAD_TYPE`. Newer RTCP packets, such as the feedback messages of RFC 4585,
look like valid RTP to it.

## Write a packet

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

This copies the payload. At high bitrates, write only the header and let the socket gather the two:

```c
uint8_t bytes[RTP_FIXED_HEADER_SIZE];
size_t header_size;
if (rtp_header_write(&header, bytes, sizeof(bytes), &header_size) == RTP_STATUS_OK)
{
    struct iovec parts[] = {{bytes, header_size}, {payload, payload_size}};
    writev(socket, parts, 2);
}
```

`rtp_header_size` tells you how much of a datagram the header takes, before you have a payload or
extension to put in it. Use it to work out how much payload fits.

Set `padding_size` to have `rtp_packet_write` pad the packet. Some payload formats, such as SMPTE
ST 2110-20, define padding of their own inside the payload; that is payload to librtp.

## Header extensions

Read RFC 8285 elements from a parsed packet:

```c
rtp_extension_element element;
size_t cursor = 0;
while (rtp_packet_view_next_element(&view, &cursor, &element) == RTP_STATUS_OK)
{
    handle_element(element.id, element.data, element.size);
}
```

The loop also ends at a malformed element or a profile other than RFC 8285's. If you need to know,
check that the last status was `RTP_STATUS_NO_MORE_ELEMENTS`.

To write elements, put them in the header:

```c
const rtp_extension_element elements[] = {{1, timecode, sizeof(timecode)}};

header.extension_present = 1;
header.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
header.extension_elements = elements;
header.extension_element_count = 1;
```

Use `RTP_EXTENSION_PROFILE_ONE_BYTE` when every ID is at most 14 and every element holds 1-16 bytes,
and `RTP_EXTENSION_PROFILE_TWO_BYTE` otherwise. For any other profile, or to forward an extension
unchanged, set `extension_data` and `extension_size` instead.

[`include/rtp/rtp.h`](include/rtp/rtp.h) documents every function, field, and status. When a
function returns an error, it has written nothing.

## Standards

| Covers | Standard |
| --- | --- |
| Header, CSRC list, extension, and padding | RFC 3550 §5.1, §5.3.1 |
| Reserved payload types 72-76 | RFC 3551 §6, RFC 5761 §4 |
| One-byte and two-byte extension elements | RFC 8285 §4 |
| Reading cryptex extension profiles | RFC 9335 §5 |

## Test

```sh
make check
```

This runs the unit tests and clang-tidy. With `ffmpeg` and `tshark` installed, it also exchanges
packets with FFmpeg and has Wireshark dissect them. [AGENTS.md](AGENTS.md) covers contributing.

## Status

Version 0.2. The API may change before 1.0; the [changelog](CHANGELOG.md) lists each change.
Developed with AI assistance. Licensed under the [Apache License 2.0](LICENSE).
