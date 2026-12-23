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

You need a C17 compiler. The header also compiles as C++11.

With CMake 3.21 or newer:

```cmake
include(FetchContent)
FetchContent_Declare(librtp GIT_REPOSITORY https://github.com/johind/librtp.git GIT_TAG v0.1.0)
FetchContent_MakeAvailable(librtp)
target_link_libraries(your_app PRIVATE rtp::rtp)
```

After `cmake --install`, `find_package(rtp 0.1 CONFIG REQUIRED)` provides the same target. With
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
decide. Decrypt SRTP first, and separate RTCP first if it shares the port (RFC 5761): librtp rejects
the common RTCP types, but not all of them.

## Write a packet

```c
rtp_packet packet = {
    .payload_type = 96,
    .marker = last_packet_of_frame,
    .sequence_number = sequence_number++,
    .timestamp = timestamp,
    .ssrc = ssrc,
    .payload = payload,
    .payload_size = payload_size,
};
uint8_t datagram[1500];
size_t written;
if (rtp_packet_write(&packet, datagram, sizeof(datagram), &written) == RTP_STATUS_OK)
{
    send(socket, datagram, written, 0);
}
```

To avoid copying the payload, build it in place: `rtp_packet_header_size` tells you where it starts
in `datagram`. Point `packet.payload` there, and `rtp_packet_write` only adds the header.

## Header extensions

Read RFC 8285 elements from a parsed packet:

```c
rtp_extension_iterator iterator;
rtp_extension_element element;
if (view.extension_present &&
    rtp_extension_iterator_init(&iterator, view.extension_profile, view.extension_data,
                                view.extension_size) == RTP_STATUS_OK)
{
    while (rtp_extension_iterator_next(&iterator, &element) == RTP_STATUS_OK)
    {
        handle_element(element.id, element.data, element.size);
    }
}
```

`rtp_extension_write` encodes elements into a buffer that you then pass as `extension_data`. Use
`RTP_EXTENSION_PROFILE_ONE_BYTE` when every ID is at most 14 and every element holds 1-16 bytes, and
`RTP_EXTENSION_PROFILE_TWO_BYTE` otherwise.

[`include/rtp/rtp.h`](include/rtp/rtp.h) documents every function, field, and status. When a
function returns an error, it has written nothing.

## Standards

| Covers | Standard |
| --- | --- |
| Header, CSRC list, extension, and padding | RFC 3550 §5.1, §5.3.1 |
| Reserved payload types 72-76 | RFC 3551 §6 |
| One-byte and two-byte extension elements | RFC 8285 §4 |
| Reading cryptex extension profiles | RFC 9335 §5 |

## Test

```sh
make check
```

This runs the unit tests and clang-tidy. With `ffmpeg` and `tshark` installed, it also exchanges
packets with FFmpeg and has Wireshark dissect them. [AGENTS.md](AGENTS.md) covers contributing.

## Status

Version 0.1. The API may change before 1.0; the [changelog](CHANGELOG.md) lists each change.
Developed with AI assistance. Licensed under the [Apache License 2.0](LICENSE).
