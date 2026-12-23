/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RTP_RTP_H
#define RTP_RTP_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(RTP_SHARED)
#if defined(RTP_BUILDING_LIBRARY)
#define RTP_API __declspec(dllexport)
#else
#define RTP_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define RTP_API __attribute__((visibility("default")))
#else
#define RTP_API
#endif

#ifdef __cplusplus
extern "C"
{
#endif

#define RTP_VERSION_MAJOR 0
#define RTP_VERSION_MINOR 1
#define RTP_VERSION_PATCH 0

/* The fixed header, without the CSRC list and extension that rtp_packet_header_size adds. */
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
    /* A null required pointer, a misaligned or unflagged extension size, an invalid iterator, or
     * input data that overlaps the output. */
    RTP_STATUS_INVALID_ARGUMENT,
    /* The datagram ends inside the header, CSRC list, or extension, or the P bit is set with no
     * bytes after them. */
    RTP_STATUS_TRUNCATED_INPUT,
    RTP_STATUS_BUFFER_TOO_SMALL,
    /* A payload type above 127 or in 72-76, an element ID or size outside its form's range, or a
     * CSRC index past the list. */
    RTP_STATUS_FIELD_OUT_OF_RANGE,
    /* An invalid padding count, or an extension element that runs past the extension. */
    RTP_STATUS_MALFORMED_PACKET,
    RTP_STATUS_UNSUPPORTED_VERSION,
    /* More than 15 CSRCs, an extension over 65,535 words, or a size overflow. */
    RTP_STATUS_LIMIT_EXCEEDED,
    /* An extension profile the called function does not support. */
    RTP_STATUS_UNSUPPORTED_PROFILE,
    /* Not an error: the extension iterator has returned every element. */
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

/* A packet to write, in host byte order. Zero-initialize it and set the fields you need. */
typedef struct rtp_packet
{
    const uint32_t *csrcs;
    const uint8_t *extension_data;
    const uint8_t *payload;
    size_t extension_size; /* A multiple of 4; requires extension_present. */
    size_t payload_size;
    uint32_t timestamp;
    uint32_t ssrc;
    uint16_t sequence_number;
    uint16_t extension_profile;
    uint8_t csrc_count;        /* 0-15. */
    uint8_t payload_type;      /* 0-127, except 72-76. */
    uint8_t marker;            /* Nonzero sets the M bit. */
    uint8_t extension_present; /* Nonzero sets the X bit, even with no extension data. */
    uint8_t padding_size;      /* Nonzero sets the P bit; includes the count byte. */
} rtp_packet;

/* One RFC 8285 header extension element. A parsed element borrows the extension bytes; data
 * points to the element's position in the extension even when size is 0. */
typedef struct rtp_extension_element
{
    const uint8_t *data;
    size_t size;
    uint8_t id;
} rtp_extension_element;

/* Walks the elements of one header extension. Its fields are private. */
typedef struct rtp_extension_iterator
{
    const uint8_t *data;
    size_t size;
    size_t offset;
    uint8_t two_byte;
} rtp_extension_iterator;

/* Every function leaves its outputs unchanged when it returns an error. A null pointer argument
 * returns RTP_STATUS_INVALID_ARGUMENT before any field is checked; a null pointer inside an
 * rtp_packet or element is checked with the other fields. Breaking a "must" below is undefined
 * behavior, not an error status. */

/* Parses one complete datagram into a view of its fields. */
RTP_API rtp_status rtp_packet_parse(const uint8_t *input, size_t input_size,
                                    rtp_packet_view *packet);
/* Reads the CSRC at index in host byte order. The view must come from rtp_packet_parse. */
RTP_API rtp_status rtp_packet_view_csrc(const rtp_packet_view *packet, size_t index,
                                        uint32_t *csrc);
/* Bytes before the payload: the fixed header, the CSRC list, and the header extension. Ignores
 * the payload, padding, and payload type fields. */
RTP_API rtp_status rtp_packet_header_size(const rtp_packet *packet, size_t *header_size);
/* The exact number of bytes rtp_packet_write writes for this packet. */
RTP_API rtp_status rtp_packet_size(const rtp_packet *packet, size_t *packet_size);
/* Writes the packet to output. The CSRCs, extension data, and payload must not overlap the bytes
 * written, except a payload that already sits where the packet puts it, which is not copied.
 * The packet itself and written must lie outside output. */
RTP_API rtp_status rtp_packet_write(const rtp_packet *packet, uint8_t *output,
                                    size_t output_capacity, size_t *written);

/* Reads the extension of a parsed packet: pass its extension_profile, extension_data, and
 * extension_size. Accepts the one-byte, two-byte, and cryptex profiles; size must be a multiple
 * of 4. */
RTP_API rtp_status rtp_extension_iterator_init(rtp_extension_iterator *iterator, uint16_t profile,
                                               const uint8_t *data, size_t size);
/* Returns RTP_STATUS_NO_MORE_ELEMENTS after the last element. Zero bytes are skipped as padding
 * in both forms, so a two-byte element with ID 0 is never reported. */
RTP_API rtp_status rtp_extension_iterator_next(rtp_extension_iterator *iterator,
                                               rtp_extension_element *element);
/* Measures and writes the elements in the given form, padded to a multiple of four bytes, for
 * rtp_packet's extension_data and extension_size. The profile is RTP_EXTENSION_PROFILE_ONE_BYTE,
 * or RTP_EXTENSION_PROFILE_TWO_BYTE with any appbits. The cryptex profiles are refused: the SRTP
 * layer sets them when it encrypts. Element data must not overlap the bytes written; the element
 * array and written must lie outside output. */
RTP_API rtp_status rtp_extension_size(uint16_t profile, const rtp_extension_element *elements,
                                      size_t element_count, size_t *extension_size);
RTP_API rtp_status rtp_extension_write(uint16_t profile, const rtp_extension_element *elements,
                                       size_t element_count, uint8_t *output,
                                       size_t output_capacity, size_t *written);

#ifdef __cplusplus
}
#endif

#endif
