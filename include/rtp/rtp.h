/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RTP_RTP_H
#define RTP_RTP_H

#include <stddef.h>
#include <stdint.h>

/* CMake sets RTP_SHARED for a shared librtp and its users. A static librtp marks nothing for
 * export, so a shared library that links it does not offer these functions as its own. */
#if !defined(RTP_SHARED)
#define RTP_API
#elif !defined(_WIN32)
#define RTP_API __attribute__((visibility("default")))
#elif defined(RTP_BUILDING_LIBRARY)
#define RTP_API __declspec(dllexport)
#else
#define RTP_API __declspec(dllimport)
#endif

/* GCC, Clang, and Swift warn about an ignored status, because outputs are only set on
 * RTP_STATUS_OK. */
#if defined(__GNUC__) || defined(__clang__)
#define RTP_NODISCARD __attribute__((warn_unused_result))
#else
#define RTP_NODISCARD
#endif

#ifdef __cplusplus
extern "C"
{
#endif

#define RTP_VERSION_MAJOR 0
#define RTP_VERSION_MINOR 2
#define RTP_VERSION_PATCH 0

/* The fixed header, without the CSRC list and extension that rtp_header_size adds. */
#define RTP_FIXED_HEADER_SIZE 12u
#define RTP_MAX_CSRC_COUNT 15u
#define RTP_MAX_PAYLOAD_TYPE 127u
/* Payload types 72-76 are reserved (RFC 3551 Section 6): with the marker bit set, their second
 * header octet equals an RTCP packet type (SR, RR, SDES, BYE, APP). */
#define RTP_FIRST_RESERVED_PAYLOAD_TYPE 72u
#define RTP_LAST_RESERVED_PAYLOAD_TYPE 76u

/* RFC 8285 header extension profiles. The low four bits of the two-byte profile are appbits. */
#define RTP_EXTENSION_PROFILE_ONE_BYTE 0xBEDEu
#define RTP_EXTENSION_PROFILE_TWO_BYTE 0x1000u
/* RFC 9335 (cryptex) profiles, which a receiver may keep after decryption. */
#define RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX 0xC0DEu
#define RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX 0xC2DEu
#define RTP_EXTENSION_ONE_BYTE_MAX_ID 14u
/* The most data bytes one element carries in each form. */
#define RTP_EXTENSION_ONE_BYTE_MAX_ELEMENT_SIZE 16u
#define RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE 255u

typedef enum rtp_status
{
    RTP_STATUS_OK = 0,
    /* A null required pointer, extension fields that contradict each other, a cursor past the
     * extension, padding for a header alone, or input data that overlaps the output. */
    RTP_STATUS_INVALID_ARGUMENT,
    /* The datagram ends inside the header, CSRC list, or extension, or the P bit is set with no
     * bytes after them. */
    RTP_STATUS_TRUNCATED_INPUT,
    RTP_STATUS_BUFFER_TOO_SMALL,
    /* A value its wire field or RFC 8285 form cannot hold, or a CSRC index past the list. */
    RTP_STATUS_FIELD_OUT_OF_RANGE,
    /* A payload type of 72-76. From rtp_packet_parse, usually an RTCP packet. */
    RTP_STATUS_RESERVED_PAYLOAD_TYPE,
    /* An invalid padding count, or an extension element that runs past the extension. */
    RTP_STATUS_MALFORMED_PACKET,
    RTP_STATUS_UNSUPPORTED_VERSION,
    /* An extension profile the called function does not support. */
    RTP_STATUS_UNSUPPORTED_PROFILE,
    /* Not an error: every extension element has been read. */
    RTP_STATUS_NO_MORE_ELEMENTS
} rtp_status;

/* A parsed packet. The pointers borrow the input bytes and stay valid only as long as they do.
 * Check the size fields before reading: payload always points to where the payload sits in the
 * input (even when payload_size is 0), and extension_data is non-NULL whenever extension_present
 * is set (even when extension_size is 0). */
typedef struct rtp_packet_view
{
    const uint8_t *csrc_data;      /* csrc_count network-order entries, or NULL. */
    const uint8_t *extension_data; /* NULL when extension_present is 0. */
    const uint8_t *payload;        /* Between the header and the padding. */
    size_t extension_size;         /* Bytes after the four-byte extension header. */
    size_t payload_size;
    uint32_t timestamp;
    uint32_t ssrc;
    uint16_t sequence_number;
    uint16_t extension_profile; /* 0 when extension_present is 0. */
    uint8_t csrc_count;
    uint8_t payload_type;
    uint8_t marker;            /* 0 or 1. */
    uint8_t extension_present; /* 0 or 1. */
    uint8_t padding_size;      /* Including the count byte; 0 when the P bit is clear. */
} rtp_packet_view;

/* One RFC 8285 header extension element. A parsed element borrows the extension bytes; data
 * points to the element's position in the extension even when size is 0. */
typedef struct rtp_extension_element
{
    uint8_t id;
    const uint8_t *data;
    size_t size;
} rtp_extension_element;

/* A header to write, in host byte order. Zero-initialize it and set the fields you need. */
typedef struct rtp_header
{
    const uint32_t *csrcs;
    /* The extension comes from one of two places. A profile, count, or size needs
     * extension_present, and a pointer is ignored while its count or size is 0.
     * - extension_elements, which are encoded for you. The profile is
     *   RTP_EXTENSION_PROFILE_ONE_BYTE, or RTP_EXTENSION_PROFILE_TWO_BYTE with any appbits. The
     *   cryptex profiles are refused: the SRTP layer sets them when it encrypts.
     * - extension_data, bytes that are copied as they are, for any profile. */
    const rtp_extension_element *extension_elements;
    const uint8_t *extension_data;
    size_t extension_element_count;
    size_t extension_size; /* Bytes at extension_data: a multiple of 4, at most 262,140. */
    uint32_t timestamp;
    uint32_t ssrc;
    uint16_t sequence_number;
    uint16_t extension_profile;
    uint8_t csrc_count;        /* 0-15. */
    uint8_t payload_type;      /* 0-127, except 72-76. */
    uint8_t marker;            /* Nonzero sets the M bit. */
    uint8_t extension_present; /* Nonzero sets the X bit, even for an empty extension. */
    uint8_t padding_size;      /* Nonzero sets the P bit; includes the count byte. */
} rtp_header;

/* Every function leaves its outputs unchanged when it returns an error. A null pointer argument
 * returns RTP_STATUS_INVALID_ARGUMENT before any field is checked, except a null payload of size 0;
 * a null pointer inside an rtp_header or element is checked with the other fields. Breaking a
 * "must" below is undefined behavior, not an error status. */

/* Parses one complete datagram into a view of its fields. */
RTP_API RTP_NODISCARD rtp_status rtp_packet_parse(const uint8_t *input, size_t input_size,
                                                  rtp_packet_view *packet);
/* Reads the CSRC at index in host byte order. The view must come from rtp_packet_parse. */
RTP_API RTP_NODISCARD rtp_status rtp_packet_view_csrc(const rtp_packet_view *packet, size_t index,
                                                      uint32_t *csrc);
/* Reads the RFC 8285 element at *cursor and moves *cursor past it. Start with *cursor at 0. Returns
 * RTP_STATUS_NO_MORE_ELEMENTS after the last element, and for a packet without an extension.
 * Accepts the one-byte, two-byte, and cryptex profiles. Zero bytes are skipped as padding in both
 * forms, so a two-byte element with ID 0 is never reported. The view must come from
 * rtp_packet_parse. */
RTP_API RTP_NODISCARD rtp_status rtp_packet_view_next_element(const rtp_packet_view *packet,
                                                              size_t *cursor,
                                                              rtp_extension_element *element);

/* The bytes before the payload: the fixed header, the CSRC list, and the header extension. Works
 * before the CSRCs, the element data, and the extension data exist: their pointers may be null. */
RTP_API RTP_NODISCARD rtp_status rtp_header_size(const rtp_header *header, size_t *header_size);
/* Writes a whole packet: the header, a copy of the payload, and the padding. The payload may lie
 * anywhere, even in output. Returns RTP_STATUS_INVALID_ARGUMENT if the CSRCs, element data, or
 * extension data overlap the bytes written. The header, its element array, and packet_size must
 * lie outside output. */
RTP_API RTP_NODISCARD rtp_status rtp_packet_write(const rtp_header *header, const uint8_t *payload,
                                                  size_t payload_size, uint8_t *output,
                                                  size_t output_capacity, size_t *packet_size);
/* Writes only the header, for a payload that is sent from its own buffer or stored behind the
 * header by the caller. Works like rtp_packet_write, but returns RTP_STATUS_INVALID_ARGUMENT for a
 * padding_size, because the padding goes after the payload. */
RTP_API RTP_NODISCARD rtp_status rtp_header_write(const rtp_header *header, uint8_t *output,
                                                  size_t output_capacity, size_t *header_size);

#ifdef __cplusplus
}
#endif

#endif
