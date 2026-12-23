/* SPDX-License-Identifier: Apache-2.0 */
#include "rtp/rtp.h"

#include <string.h>

/* The largest extension is 65,535 words, and sizes are checked in size_t. */
_Static_assert(SIZE_MAX >= UINT32_MAX, "librtp needs a size_t of at least 32 bits");

/* The fixed header (RFC 3550 Section 5.1). */
#define PROTOCOL_VERSION 2u
#define VERSION_SHIFT 6u
#define PADDING_BIT 0x20u
#define EXTENSION_BIT 0x10u
#define CSRC_COUNT_MASK 0x0fu
#define MARKER_BIT 0x80u
#define PAYLOAD_TYPE_MASK 0x7fu
#define SEQUENCE_NUMBER_OFFSET 2u
#define TIMESTAMP_OFFSET 4u
#define SSRC_OFFSET 8u
#define CSRC_SIZE 4u

/* The header extension starts with a 16-bit profile and a 16-bit length that counts 32-bit words
 * (RFC 3550 Section 5.3.1). */
#define EXTENSION_HEADER_SIZE 4u
#define EXTENSION_LENGTH_OFFSET 2u
#define EXTENSION_WORD_SIZE 4u

/* A one-byte element header holds the ID in its high nibble and the data size minus one in its
 * low nibble. ID 15 ends the extension (RFC 8285 Section 4.2). */
#define ONE_BYTE_ELEMENT_HEADER_SIZE 1u
#define ONE_BYTE_ID_SHIFT 4u
#define ONE_BYTE_SIZE_MASK 0x0fu
#define ONE_BYTE_TERMINATING_ID 15u

/* The two-byte profile is 0x100 followed by four appbits, which a receiver ignores (RFC 8285
 * Section 4.3). */
#define TWO_BYTE_PROFILE_MASK 0xfff0u
/* A two-byte element header holds the ID, then the data size. */
#define TWO_BYTE_ELEMENT_HEADER_SIZE 2u

/* Every element takes at least two bytes in either form, so more than this many cannot fit in
 * the 16-bit word count. */
#define EXTENSION_MAX_ELEMENT_COUNT ((size_t)UINT16_MAX * EXTENSION_WORD_SIZE / 2u)

static uint16_t read_u16(const uint8_t *bytes)
{
    return (uint16_t)(((uint32_t)bytes[0] << 8u) | bytes[1]);
}

static uint32_t read_u32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24u) | ((uint32_t)bytes[1] << 16u) | ((uint32_t)bytes[2] << 8u) |
           bytes[3];
}

static void write_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value >> 8u);
    bytes[1] = (uint8_t)value;
}

static void write_u32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value >> 24u);
    bytes[1] = (uint8_t)(value >> 16u);
    bytes[2] = (uint8_t)(value >> 8u);
    bytes[3] = (uint8_t)value;
}

static rtp_status add_size(size_t value, size_t addition, size_t *result)
{
    if (addition > SIZE_MAX - value)
    {
        return RTP_STATUS_LIMIT_EXCEEDED;
    }
    *result = value + addition;
    return RTP_STATUS_OK;
}

static int ranges_overlap(const void *left, size_t left_size, const void *right, size_t right_size)
{
    const uintptr_t left_start = (uintptr_t)left;
    const uintptr_t right_start = (uintptr_t)right;
    uintptr_t left_end;
    uintptr_t right_end;

    if (left_size == 0u || right_size == 0u)
    {
        return 0;
    }
    if (left_size > UINTPTR_MAX - left_start || right_size > UINTPTR_MAX - right_start)
    {
        return 1;
    }
    left_end = left_start + (uintptr_t)left_size;
    right_end = right_start + (uintptr_t)right_size;
    return left_start < right_end && right_start < left_end;
}

static int is_reserved_payload_type(uint8_t payload_type)
{
    return payload_type >= RTP_FIRST_RESERVED_PAYLOAD_TYPE &&
           payload_type <= RTP_LAST_RESERVED_PAYLOAD_TYPE;
}

rtp_status rtp_packet_parse(const uint8_t *input, size_t input_size, rtp_packet_view *packet)
{
    rtp_packet_view view = {0};
    size_t offset = RTP_FIXED_HEADER_SIZE;
    size_t remaining;

    if (input == NULL || packet == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (input_size < RTP_FIXED_HEADER_SIZE)
    {
        return RTP_STATUS_TRUNCATED_INPUT;
    }
    if ((input[0] >> VERSION_SHIFT) != PROTOCOL_VERSION)
    {
        return RTP_STATUS_UNSUPPORTED_VERSION;
    }
    view.payload_type = (uint8_t)(input[1] & PAYLOAD_TYPE_MASK);
    /* Rejects RTCP SR, RR, SDES, BYE, and APP packets, whose second octet reads as a reserved
     * payload type. */
    if (is_reserved_payload_type(view.payload_type))
    {
        return RTP_STATUS_FIELD_OUT_OF_RANGE;
    }
    view.marker = (uint8_t)((input[1] & MARKER_BIT) != 0u);
    view.sequence_number = read_u16(input + SEQUENCE_NUMBER_OFFSET);
    view.timestamp = read_u32(input + TIMESTAMP_OFFSET);
    view.ssrc = read_u32(input + SSRC_OFFSET);

    view.csrc_count = (uint8_t)(input[0] & CSRC_COUNT_MASK);
    if (input_size - offset < (size_t)view.csrc_count * CSRC_SIZE)
    {
        return RTP_STATUS_TRUNCATED_INPUT;
    }
    view.csrc_data = view.csrc_count == 0u ? NULL : input + offset;
    offset += (size_t)view.csrc_count * CSRC_SIZE;

    view.extension_present = (uint8_t)((input[0] & EXTENSION_BIT) != 0u);
    if (view.extension_present != 0u)
    {
        if (input_size - offset < EXTENSION_HEADER_SIZE)
        {
            return RTP_STATUS_TRUNCATED_INPUT;
        }
        view.extension_profile = read_u16(input + offset);
        view.extension_size =
            (size_t)read_u16(input + offset + EXTENSION_LENGTH_OFFSET) * EXTENSION_WORD_SIZE;
        offset += EXTENSION_HEADER_SIZE;
        if (input_size - offset < view.extension_size)
        {
            return RTP_STATUS_TRUNCATED_INPUT;
        }
        view.extension_data = input + offset;
        offset += view.extension_size;
    }

    remaining = input_size - offset;
    if ((input[0] & PADDING_BIT) != 0u)
    {
        if (remaining == 0u)
        {
            return RTP_STATUS_TRUNCATED_INPUT;
        }
        /* The count includes itself, so it is at least 1, and it may cover every byte after the
         * header. RFC 3550 Appendix A.1 suggests a count less than that, but Section 5.1 does
         * not require a payload, so a packet of only padding parses with an empty payload. */
        view.padding_size = input[input_size - 1u];
        if (view.padding_size == 0u || view.padding_size > remaining)
        {
            return RTP_STATUS_MALFORMED_PACKET;
        }
        remaining -= view.padding_size;
    }
    view.payload = input + offset;
    view.payload_size = remaining;

    *packet = view;
    return RTP_STATUS_OK;
}

rtp_status rtp_packet_view_csrc(const rtp_packet_view *packet, size_t index, uint32_t *csrc)
{
    if (packet == NULL || csrc == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (index >= packet->csrc_count)
    {
        return RTP_STATUS_FIELD_OUT_OF_RANGE;
    }
    *csrc = read_u32(packet->csrc_data + index * CSRC_SIZE);
    return RTP_STATUS_OK;
}

/* Where rtp_packet_write puts the payload, and how many bytes it writes. */
typedef struct packet_layout
{
    size_t header_size;
    size_t packet_size;
} packet_layout;

/* Checks the header fields and measures the fixed header, CSRC list, and extension. */
static rtp_status measure_header(const rtp_packet *packet, size_t *header_size)
{
    size_t total;
    rtp_status status;

    if (packet->csrc_count > RTP_MAX_CSRC_COUNT)
    {
        return RTP_STATUS_LIMIT_EXCEEDED;
    }
    if ((packet->extension_present == 0u && packet->extension_size != 0u) ||
        packet->extension_size % EXTENSION_WORD_SIZE != 0u)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (packet->extension_size / EXTENSION_WORD_SIZE > UINT16_MAX)
    {
        return RTP_STATUS_LIMIT_EXCEEDED;
    }
    if (packet->csrc_count != 0u && packet->csrcs == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (packet->extension_size != 0u && packet->extension_data == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }

    total = RTP_FIXED_HEADER_SIZE + (size_t)packet->csrc_count * CSRC_SIZE;
    if (packet->extension_present != 0u)
    {
        status = add_size(total, EXTENSION_HEADER_SIZE + packet->extension_size, &total);
        if (status != RTP_STATUS_OK)
        {
            return status;
        }
    }
    *header_size = total;
    return RTP_STATUS_OK;
}

/* Checks every field and measures the whole packet. */
static rtp_status measure_packet(const rtp_packet *packet, packet_layout *layout)
{
    size_t header_size;
    size_t packet_size;
    rtp_status status;

    if (packet->payload_type > RTP_MAX_PAYLOAD_TYPE ||
        is_reserved_payload_type(packet->payload_type))
    {
        return RTP_STATUS_FIELD_OUT_OF_RANGE;
    }
    if (packet->payload_size != 0u && packet->payload == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    status = measure_header(packet, &header_size);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    status = add_size(header_size, packet->payload_size, &packet_size);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    status = add_size(packet_size, packet->padding_size, &packet_size);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    layout->header_size = header_size;
    layout->packet_size = packet_size;
    return RTP_STATUS_OK;
}

rtp_status rtp_packet_header_size(const rtp_packet *packet, size_t *header_size)
{
    if (packet == NULL || header_size == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    return measure_header(packet, header_size);
}

rtp_status rtp_packet_size(const rtp_packet *packet, size_t *packet_size)
{
    packet_layout layout;
    rtp_status status;

    if (packet == NULL || packet_size == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    status = measure_packet(packet, &layout);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    *packet_size = layout.packet_size;
    return RTP_STATUS_OK;
}

rtp_status rtp_packet_write(const rtp_packet *packet, uint8_t *output, size_t output_capacity,
                            size_t *written)
{
    packet_layout layout;
    size_t offset = RTP_FIXED_HEADER_SIZE;
    int payload_in_place;
    rtp_status status;

    if (packet == NULL || output == NULL || written == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    status = measure_packet(packet, &layout);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    if (output_capacity < layout.packet_size)
    {
        return RTP_STATUS_BUFFER_TOO_SMALL;
    }
    /* A payload already stored where the packet puts it is used in place, so a sender can
     * build the payload behind the header and send it without another copy. Any other input
     * data that overlaps the bytes this call writes is rejected. */
    payload_in_place = packet->payload_size != 0u && packet->payload == output + layout.header_size;
    if (ranges_overlap(output, layout.packet_size, packet->csrcs,
                       (size_t)packet->csrc_count * CSRC_SIZE) ||
        ranges_overlap(output, layout.packet_size, packet->extension_data,
                       packet->extension_size) ||
        (!payload_in_place &&
         ranges_overlap(output, layout.packet_size, packet->payload, packet->payload_size)))
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }

    output[0] =
        (uint8_t)((PROTOCOL_VERSION << VERSION_SHIFT) |
                  (packet->padding_size != 0u ? PADDING_BIT : 0u) |
                  (packet->extension_present != 0u ? EXTENSION_BIT : 0u) | packet->csrc_count);
    output[1] = (uint8_t)((packet->marker != 0u ? MARKER_BIT : 0u) | packet->payload_type);
    write_u16(output + SEQUENCE_NUMBER_OFFSET, packet->sequence_number);
    write_u32(output + TIMESTAMP_OFFSET, packet->timestamp);
    write_u32(output + SSRC_OFFSET, packet->ssrc);

    for (size_t index = 0u; index < packet->csrc_count; ++index)
    {
        write_u32(output + offset, packet->csrcs[index]);
        offset += CSRC_SIZE;
    }
    if (packet->extension_present != 0u)
    {
        write_u16(output + offset, packet->extension_profile);
        write_u16(output + offset + EXTENSION_LENGTH_OFFSET,
                  (uint16_t)(packet->extension_size / EXTENSION_WORD_SIZE));
        offset += EXTENSION_HEADER_SIZE;
        if (packet->extension_size != 0u)
        {
            memcpy(output + offset, packet->extension_data, packet->extension_size);
            offset += packet->extension_size;
        }
    }
    if (packet->payload_size != 0u)
    {
        if (!payload_in_place)
        {
            memcpy(output + offset, packet->payload, packet->payload_size);
        }
        offset += packet->payload_size;
    }
    if (packet->padding_size != 0u)
    {
        memset(output + offset, 0, packet->padding_size);
        output[offset + packet->padding_size - 1u] = packet->padding_size;
        offset += packet->padding_size;
    }
    *written = offset;
    return RTP_STATUS_OK;
}

/* The element layout of one RFC 8285 form (Sections 4.2 and 4.3). */
typedef struct extension_form
{
    uint8_t two_byte;
    size_t max_id;
    size_t min_element_size;
    size_t max_element_size;
} extension_form;

static const extension_form one_byte_form = {
    .two_byte = 0u,
    .max_id = RTP_EXTENSION_ONE_BYTE_MAX_ID,
    .min_element_size = 1u,
    .max_element_size = RTP_EXTENSION_ONE_BYTE_MAX_ELEMENT_SIZE,
};
static const extension_form two_byte_form = {
    .two_byte = 1u,
    .max_id = UINT8_MAX,
    .min_element_size = 0u,
    .max_element_size = RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE,
};

static size_t element_header_size(const extension_form *form)
{
    return form->two_byte != 0u ? TWO_BYTE_ELEMENT_HEADER_SIZE : ONE_BYTE_ELEMENT_HEADER_SIZE;
}

/* The form an RFC 8285 profile announces, ignoring the two-byte appbits, or NULL for any other
 * profile. */
static const extension_form *find_extension_form(uint16_t profile)
{
    if (profile == RTP_EXTENSION_PROFILE_ONE_BYTE)
    {
        return &one_byte_form;
    }
    if ((profile & TWO_BYTE_PROFILE_MASK) == RTP_EXTENSION_PROFILE_TWO_BYTE)
    {
        return &two_byte_form;
    }
    return NULL;
}

/* A cryptex profile frames its elements like its RFC 8285 counterpart (RFC 9335 Sections 5 and
 * 6.3). */
static uint16_t without_cryptex(uint16_t profile)
{
    if (profile == RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX)
    {
        return RTP_EXTENSION_PROFILE_ONE_BYTE;
    }
    if (profile == RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX)
    {
        return RTP_EXTENSION_PROFILE_TWO_BYTE;
    }
    return profile;
}

rtp_status rtp_extension_iterator_init(rtp_extension_iterator *iterator, uint16_t profile,
                                       const uint8_t *data, size_t size)
{
    const extension_form *form = find_extension_form(without_cryptex(profile));
    rtp_extension_iterator result = {0};

    if (iterator == NULL || (data == NULL && size != 0u))
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (form == NULL)
    {
        return RTP_STATUS_UNSUPPORTED_PROFILE;
    }
    if (size % EXTENSION_WORD_SIZE != 0u)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    result.data = data;
    result.size = size;
    result.two_byte = form->two_byte;
    *iterator = result;
    return RTP_STATUS_OK;
}

rtp_status rtp_extension_iterator_next(rtp_extension_iterator *iterator,
                                       rtp_extension_element *element)
{
    rtp_extension_element result;
    size_t offset;

    if (iterator == NULL || element == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (iterator->offset > iterator->size || (iterator->data == NULL && iterator->size != 0u))
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }

    /* Padding bytes are zero in both forms and may sit between elements (RFC 8285 Section
     * 4.1.2). In the two-byte form a zero byte could also start an ID-0 element, which that
     * section says ends the extension; the two readings cannot be told apart, so a zero byte is
     * always padding, as in libwebrtc. */
    offset = iterator->offset;
    while (offset < iterator->size && iterator->data[offset] == 0u)
    {
        ++offset;
    }
    if (offset == iterator->size)
    {
        return RTP_STATUS_NO_MORE_ELEMENTS;
    }

    if (iterator->two_byte == 0u)
    {
        result.id = (uint8_t)(iterator->data[offset] >> ONE_BYTE_ID_SHIFT);
        /* ID 15, and ID 0 with a nonzero length, end the extension (RFC 8285 Sections 4.1.2
         * and 4.2). */
        if (result.id == 0u || result.id == ONE_BYTE_TERMINATING_ID)
        {
            return RTP_STATUS_NO_MORE_ELEMENTS;
        }
        result.size = (size_t)(iterator->data[offset] & ONE_BYTE_SIZE_MASK) + 1u;
        offset += ONE_BYTE_ELEMENT_HEADER_SIZE;
    }
    else
    {
        if (iterator->size - offset < TWO_BYTE_ELEMENT_HEADER_SIZE)
        {
            return RTP_STATUS_MALFORMED_PACKET;
        }
        result.id = iterator->data[offset];
        result.size = iterator->data[offset + 1u];
        offset += TWO_BYTE_ELEMENT_HEADER_SIZE;
    }
    if (iterator->size - offset < result.size)
    {
        return RTP_STATUS_MALFORMED_PACKET;
    }
    result.data = iterator->data + offset;
    iterator->offset = offset + result.size;
    *element = result;
    return RTP_STATUS_OK;
}

/* Checks every element against the form and measures the extension, padded to whole words. */
static rtp_status measure_extension(const extension_form *form,
                                    const rtp_extension_element *elements, size_t element_count,
                                    size_t *extension_size)
{
    size_t total = 0u;
    rtp_status status;

    if (element_count > EXTENSION_MAX_ELEMENT_COUNT)
    {
        return RTP_STATUS_LIMIT_EXCEEDED;
    }
    for (size_t index = 0u; index < element_count; ++index)
    {
        const rtp_extension_element *element = &elements[index];

        if (element->id == 0u || element->id > form->max_id ||
            element->size < form->min_element_size || element->size > form->max_element_size)
        {
            return RTP_STATUS_FIELD_OUT_OF_RANGE;
        }
        if (element->size != 0u && element->data == NULL)
        {
            return RTP_STATUS_INVALID_ARGUMENT;
        }
        status = add_size(total, element_header_size(form) + element->size, &total);
        if (status != RTP_STATUS_OK)
        {
            return status;
        }
    }
    status = add_size(
        total, (EXTENSION_WORD_SIZE - total % EXTENSION_WORD_SIZE) % EXTENSION_WORD_SIZE, &total);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    if (total / EXTENSION_WORD_SIZE > UINT16_MAX)
    {
        return RTP_STATUS_LIMIT_EXCEEDED;
    }
    *extension_size = total;
    return RTP_STATUS_OK;
}

rtp_status rtp_extension_size(uint16_t profile, const rtp_extension_element *elements,
                              size_t element_count, size_t *extension_size)
{
    const extension_form *form = find_extension_form(profile);

    if (extension_size == NULL || (elements == NULL && element_count != 0u))
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (form == NULL)
    {
        return RTP_STATUS_UNSUPPORTED_PROFILE;
    }
    return measure_extension(form, elements, element_count, extension_size);
}

rtp_status rtp_extension_write(uint16_t profile, const rtp_extension_element *elements,
                               size_t element_count, uint8_t *output, size_t output_capacity,
                               size_t *written)
{
    const extension_form *form = find_extension_form(profile);
    size_t extension_size;
    size_t offset = 0u;
    rtp_status status;

    if ((elements == NULL && element_count != 0u) || output == NULL || written == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (form == NULL)
    {
        return RTP_STATUS_UNSUPPORTED_PROFILE;
    }
    status = measure_extension(form, elements, element_count, &extension_size);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    if (output_capacity < extension_size)
    {
        return RTP_STATUS_BUFFER_TOO_SMALL;
    }
    for (size_t index = 0u; index < element_count; ++index)
    {
        if (ranges_overlap(output, extension_size, elements[index].data, elements[index].size))
        {
            return RTP_STATUS_INVALID_ARGUMENT;
        }
    }

    for (size_t index = 0u; index < element_count; ++index)
    {
        const rtp_extension_element *element = &elements[index];

        if (form->two_byte != 0u)
        {
            output[offset] = element->id;
            output[offset + 1u] = (uint8_t)element->size;
        }
        else
        {
            output[offset] =
                (uint8_t)(((uint32_t)element->id << ONE_BYTE_ID_SHIFT) | (element->size - 1u));
        }
        offset += element_header_size(form);
        if (element->size != 0u)
        {
            memcpy(output + offset, element->data, element->size);
            offset += element->size;
        }
    }
    memset(output + offset, 0, extension_size - offset);
    *written = extension_size;
    return RTP_STATUS_OK;
}
