# Changelog

## 0.2.0

The writer and the extension reader have a new API.

- **Breaking:** `rtp_packet` is now `rtp_header`, without the payload. `rtp_packet_write` takes the
  payload as arguments and accepts one anywhere in the output buffer.
- Add `rtp_header_write`, which writes only the header, for payloads sent from their own buffer. It
  refuses a `padding_size`, because the padding goes after the payload.
- **Breaking:** `rtp_header` takes extension elements directly, as `extension_elements` and
  `extension_element_count`. This replaces `rtp_extension_write` and `rtp_extension_size`.
- **Breaking:** `rtp_header_size` replaces `rtp_packet_header_size` and `rtp_packet_size`. It works
  before the CSRCs and the extension data exist.
- **Breaking:** Setting `extension_profile` without `extension_present` is an error.
- **Breaking:** `rtp_packet_view_next_element` reads extension elements straight from a parsed packet
  and replaces `rtp_extension_iterator`.
- **Breaking:** `id` is the first field of `rtp_extension_element`.
- **Breaking:** Payload types 72-76 return the new `RTP_STATUS_RESERVED_PAYLOAD_TYPE`, also for an
  RTCP packet shorter than an RTP header. `RTP_STATUS_FIELD_OUT_OF_RANGE` replaces
  `RTP_STATUS_LIMIT_EXCEEDED`.
- GCC, Clang, and Swift warn when a returned status is ignored.
- A shared library that links a static librtp no longer exports its functions.
- The CMake target no longer raises its users to C17, and the option
  `RTP_BUILD_DEVELOPER_TARGETS` and the `release` preset are gone.
- `make test-sanitizers` and `make fuzz` fail on undefined behavior instead of only printing it.

## 0.1.0

First release.

- Parse and write RTP packets (RFC 3550) without copying the payload.
- Read and write RFC 8285 header extension elements, and read RFC 9335 cryptex profiles.
- CMake package `rtp` (target `rtp::rtp`) and Swift package product `CRTP`.
