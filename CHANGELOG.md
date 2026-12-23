# Changelog

## 0.1.0

First release.

- Parse and write RTP packets (RFC 3550) without copying the payload.
- Read and write RFC 8285 header extension elements, and read RFC 9335 cryptex profiles.
- CMake package `rtp` (target `rtp::rtp`) and Swift package product `CRTP`.
