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
#define EXTENSION_MAX_SIZE ((size_t)UINT16_MAX * EXTENSION_WORD_SIZE)

/* A one-byte element header holds the ID in its high nibble and the data size minus one in its
 * low nibble. ID 15 ends the extension (RFC 8285 Section 4.2). */
#define ONE_BYTE_ELEMENT_HEADER_SIZE 1u
#define ONE_BYTE_ID_SHIFT 4u
#define ONE_BYTE_SIZE_MASK 0x0fu
#define ONE_BYTE_TERMINATING_ID 15u

/* The two-byte profile is 0x100 followed by four appbits, which do not change how the elements are
 * encoded (RFC 8285 Section 4.3). */
#define TWO_BYTE_PROFILE_MASK 0xfff0u
/* A two-byte element header holds the ID, then the data size. */
#define TWO_BYTE_ELEMENT_HEADER_SIZE 2u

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
    /* The first two bytes tell RTCP apart, and an RTCP BYE can be shorter than an RTP header. */
    if (input_size < 2u)
    {
        return RTP_STATUS_TRUNCATED_INPUT;
    }
    if ((input[0] >> VERSION_SHIFT) != PROTOCOL_VERSION)
    {
        return RTP_STATUS_UNSUPPORTED_VERSION;
    }
    view.payload_type = (uint8_t)(input[1] & PAYLOAD_TYPE_MASK);
    if (is_reserved_payload_type(view.payload_type))
    {
        return RTP_STATUS_RESERVED_PAYLOAD_TYPE;
    }
    if (input_size < RTP_FIXED_HEADER_SIZE)
    {
        return RTP_STATUS_TRUNCATED_INPUT;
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

/* The element layout of one RFC 8285 form (Sections 4.2 and 4.3). */
typedef struct extension_form
{
    size_t header_size;
    size_t max_id;
    size_t min_element_size;
    size_t max_element_size;
} extension_form;

static const extension_form one_byte_form = {
    .header_size = ONE_BYTE_ELEMENT_HEADER_SIZE,
    .max_id = RTP_EXTENSION_ONE_BYTE_MAX_ID,
    .min_element_size = 1u,
    .max_element_size = RTP_EXTENSION_ONE_BYTE_MAX_ELEMENT_SIZE,
};
static const extension_form two_byte_form = {
    .header_size = TWO_BYTE_ELEMENT_HEADER_SIZE,
    .max_id = UINT8_MAX,
    .min_element_size = 0u,
    .max_element_size = RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE,
};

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

rtp_status rtp_packet_view_next_element(const rtp_packet_view *packet, size_t *cursor,
                                        rtp_extension_element *element)
{
    const extension_form *form;
    const uint8_t *data;
    rtp_extension_element result;
    size_t offset;
    size_t size;

    if (packet == NULL || cursor == NULL || element == NULL || *cursor > packet->extension_size)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (packet->extension_present == 0u)
    {
        return RTP_STATUS_NO_MORE_ELEMENTS;
    }
    form = find_extension_form(without_cryptex(packet->extension_profile));
    if (form == NULL)
    {
        return RTP_STATUS_UNSUPPORTED_PROFILE;
    }

    /* Padding bytes are zero in both forms and may sit between elements (RFC 8285 Section
     * 4.1.2). In the two-byte form a zero byte could also start an ID-0 element, which that
     * section says ends the extension; the two readings cannot be told apart, so a zero byte is
     * always padding, as in libwebrtc. */
    data = packet->extension_data;
    size = packet->extension_size;
    offset = *cursor;
    while (offset < size && data[offset] == 0u)
    {
        ++offset;
    }
    if (offset == size)
    {
        return RTP_STATUS_NO_MORE_ELEMENTS;
    }
    if (size - offset < form->header_size)
    {
        return RTP_STATUS_MALFORMED_PACKET;
    }

    if (form == &one_byte_form)
    {
        result.id = (uint8_t)(data[offset] >> ONE_BYTE_ID_SHIFT);
        /* ID 15, and ID 0 with a nonzero length, end the extension (RFC 8285 Sections 4.1.2
         * and 4.2). */
        if (result.id == 0u || result.id == ONE_BYTE_TERMINATING_ID)
        {
            return RTP_STATUS_NO_MORE_ELEMENTS;
        }
        result.size = (size_t)(data[offset] & ONE_BYTE_SIZE_MASK) + 1u;
    }
    else
    {
        result.id = data[offset];
        result.size = data[offset + 1u];
    }
    offset += form->header_size;
    if (size - offset < result.size)
    {
        return RTP_STATUS_MALFORMED_PACKET;
    }
    result.data = data + offset;
    *cursor = offset + result.size;
    *element = result;
    return RTP_STATUS_OK;
}

/* Checks every element's ID and size against the form and measures the extension, padded to whole
 * words. */
static rtp_status measure_elements(uint16_t profile, const rtp_extension_element *elements,
                                   size_t element_count, size_t *extension_size)
{
    const extension_form *form = find_extension_form(profile);
    size_t total = 0u;

    if (elements == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (form == NULL)
    {
        return RTP_STATUS_UNSUPPORTED_PROFILE;
    }

    for (size_t index = 0u; index < element_count; ++index)
    {
        const rtp_extension_element *element = &elements[index];

        if (element->id == 0u || element->id > form->max_id ||
            element->size < form->min_element_size || element->size > form->max_element_size)
        {
            return RTP_STATUS_FIELD_OUT_OF_RANGE;
        }
        total += form->header_size + element->size;
        if (total > EXTENSION_MAX_SIZE)
        {
            return RTP_STATUS_FIELD_OUT_OF_RANGE;
        }
    }
    *extension_size =
        (total + EXTENSION_WORD_SIZE - 1u) / EXTENSION_WORD_SIZE * EXTENSION_WORD_SIZE;
    return RTP_STATUS_OK;
}

/* Checks the fields that decide the header's size, and measures it. */
static rtp_status measure_header(const rtp_header *header, size_t *header_size)
{
    size_t extension_size = header->extension_size;

    if (header->csrc_count > RTP_MAX_CSRC_COUNT || extension_size > EXTENSION_MAX_SIZE)
    {
        return RTP_STATUS_FIELD_OUT_OF_RANGE;
    }
    if (extension_size % EXTENSION_WORD_SIZE != 0u ||
        (extension_size != 0u && header->extension_element_count != 0u) ||
        (header->extension_present == 0u &&
         (extension_size != 0u || header->extension_element_count != 0u ||
          header->extension_profile != 0u)))
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    if (header->extension_element_count != 0u)
    {
        const rtp_status status =
            measure_elements(header->extension_profile, header->extension_elements,
                             header->extension_element_count, &extension_size);

        if (status != RTP_STATUS_OK)
        {
            return status;
        }
    }
    *header_size = RTP_FIXED_HEADER_SIZE + (size_t)header->csrc_count * CSRC_SIZE +
                   (header->extension_present != 0u ? EXTENSION_HEADER_SIZE + extension_size : 0u);
    return RTP_STATUS_OK;
}

/* Input that a write reads must exist and lie outside the bytes it writes. */
static int is_readable(const void *input, size_t input_size, const uint8_t *output,
                       size_t output_size)
{
    return input_size == 0u ||
           (input != NULL && !ranges_overlap(output, output_size, input, input_size));
}

/* Checks everything about a packet, so that writing it cannot fail halfway. */
static rtp_status check_write(const rtp_header *header, size_t payload_size, const uint8_t *output,
                              size_t output_capacity, size_t *header_size)
{
    size_t size;
    size_t total;
    const rtp_status status = measure_header(header, &size);

    if (status != RTP_STATUS_OK)
    {
        return status;
    }
    if (header->payload_type > RTP_MAX_PAYLOAD_TYPE)
    {
        return RTP_STATUS_FIELD_OUT_OF_RANGE;
    }
    if (is_reserved_payload_type(header->payload_type))
    {
        return RTP_STATUS_RESERVED_PAYLOAD_TYPE;
    }
    if (output_capacity < size + header->padding_size ||
        output_capacity - size - header->padding_size < payload_size)
    {
        return RTP_STATUS_BUFFER_TOO_SMALL;
    }
    total = size + payload_size + header->padding_size;
    if (!is_readable(header->csrcs, (size_t)header->csrc_count * CSRC_SIZE, output, total) ||
        !is_readable(header->extension_data, header->extension_size, output, total))
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    for (size_t index = 0u; index < header->extension_element_count; ++index)
    {
        const rtp_extension_element *element = &header->extension_elements[index];

        if (!is_readable(element->data, element->size, output, total))
        {
            return RTP_STATUS_INVALID_ARGUMENT;
        }
    }
    *header_size = size;
    return RTP_STATUS_OK;
}

/* Writes the elements and zeros up to size, which measure_elements returned for them. */
static void encode_elements(const rtp_header *header, uint8_t *output, size_t size)
{
    size_t offset = 0u;

    for (size_t index = 0u; index < header->extension_element_count; ++index)
    {
        const rtp_extension_element *element = &header->extension_elements[index];

        if (header->extension_profile == RTP_EXTENSION_PROFILE_ONE_BYTE)
        {
            output[offset++] =
                (uint8_t)(((uint32_t)element->id << ONE_BYTE_ID_SHIFT) | (element->size - 1u));
        }
        else
        {
            output[offset++] = element->id;
            output[offset++] = (uint8_t)element->size;
        }
        if (element->size != 0u)
        {
            memcpy(output + offset, element->data, element->size);
            offset += element->size;
        }
    }
    memset(output + offset, 0, size - offset);
}

/* Writes a header that check_write has accepted and measured. */
static void encode_header(const rtp_header *header, uint8_t *output, size_t header_size)
{
    size_t offset = RTP_FIXED_HEADER_SIZE;

    output[0] =
        (uint8_t)((PROTOCOL_VERSION << VERSION_SHIFT) |
                  (header->padding_size != 0u ? PADDING_BIT : 0u) |
                  (header->extension_present != 0u ? EXTENSION_BIT : 0u) | header->csrc_count);
    output[1] = (uint8_t)((header->marker != 0u ? MARKER_BIT : 0u) | header->payload_type);
    write_u16(output + SEQUENCE_NUMBER_OFFSET, header->sequence_number);
    write_u32(output + TIMESTAMP_OFFSET, header->timestamp);
    write_u32(output + SSRC_OFFSET, header->ssrc);

    for (size_t index = 0u; index < header->csrc_count; ++index)
    {
        write_u32(output + offset, header->csrcs[index]);
        offset += CSRC_SIZE;
    }
    if (header->extension_present != 0u)
    {
        const size_t extension_size = header_size - offset - EXTENSION_HEADER_SIZE;

        write_u16(output + offset, header->extension_profile);
        write_u16(output + offset + EXTENSION_LENGTH_OFFSET,
                  (uint16_t)(extension_size / EXTENSION_WORD_SIZE));
        offset += EXTENSION_HEADER_SIZE;
        if (header->extension_size != 0u)
        {
            memcpy(output + offset, header->extension_data, extension_size);
        }
        else
        {
            encode_elements(header, output + offset, extension_size);
        }
    }
}

rtp_status rtp_header_size(const rtp_header *header, size_t *header_size)
{
    if (header == NULL || header_size == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    return measure_header(header, header_size);
}

rtp_status rtp_packet_write(const rtp_header *header, const uint8_t *payload, size_t payload_size,
                            uint8_t *output, size_t output_capacity, size_t *packet_size)
{
    size_t header_size;
    size_t total;
    rtp_status status;

    if (header == NULL || (payload == NULL && payload_size != 0u) || output == NULL ||
        packet_size == NULL)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    status = check_write(header, payload_size, output, output_capacity, &header_size);
    if (status != RTP_STATUS_OK)
    {
        return status;
    }

    /* The payload moves first, because the header may overwrite the place it comes from. */
    if (payload_size != 0u)
    {
        memmove(output + header_size, payload, payload_size);
    }
    encode_header(header, output, header_size);
    total = header_size + payload_size + header->padding_size;
    if (header->padding_size != 0u)
    {
        memset(output + header_size + payload_size, 0, header->padding_size);
        output[total - 1u] = header->padding_size;
    }
    *packet_size = total;
    return RTP_STATUS_OK;
}

rtp_status rtp_header_write(const rtp_header *header, uint8_t *output, size_t output_capacity,
                            size_t *header_size)
{
    rtp_status status;

    /* Padding goes after the payload, which this function does not write. */
    if (header == NULL || output == NULL || header_size == NULL || header->padding_size != 0u)
    {
        return RTP_STATUS_INVALID_ARGUMENT;
    }
    status = check_write(header, 0u, output, output_capacity, header_size);
    if (status == RTP_STATUS_OK)
    {
        encode_header(header, output, *header_size);
    }
    return status;
}
