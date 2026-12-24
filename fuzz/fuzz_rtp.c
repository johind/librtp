/* SPDX-License-Identifier: Apache-2.0 */
#include <rtp/rtp.h>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FUZZ_MAX_EXTENSION_SIZE 252u
#define FUZZ_MAX_PAYLOAD_SIZE 255u
#define FUZZ_OUTPUT_SIZE                                                                           \
    (RTP_FIXED_HEADER_SIZE + RTP_MAX_CSRC_COUNT * 4u + 4u + FUZZ_MAX_EXTENSION_SIZE +              \
     FUZZ_MAX_PAYLOAD_SIZE + UINT8_MAX)

static uint8_t fuzz_byte(const uint8_t *data, size_t size, size_t index)
{
    return size == 0u ? 0u : data[index % size];
}

static uint16_t fuzz_u16(const uint8_t *data, size_t size, size_t index)
{
    return (uint16_t)(((uint16_t)fuzz_byte(data, size, index) << 8u) |
                      fuzz_byte(data, size, index + 1u));
}

static uint32_t fuzz_u32(const uint8_t *data, size_t size, size_t index)
{
    return ((uint32_t)fuzz_byte(data, size, index) << 24u) |
           ((uint32_t)fuzz_byte(data, size, index + 1u) << 16u) |
           ((uint32_t)fuzz_byte(data, size, index + 2u) << 8u) | fuzz_byte(data, size, index + 3u);
}

static void fuzz_writer(const uint8_t *data, size_t size)
{
    uint32_t csrcs[RTP_MAX_CSRC_COUNT];
    uint8_t extension[FUZZ_MAX_EXTENSION_SIZE];
    uint8_t payload[FUZZ_MAX_PAYLOAD_SIZE];
    uint8_t output[FUZZ_OUTPUT_SIZE];
    rtp_header input = {0};
    rtp_packet_view view;
    size_t header_size = 0u;
    size_t packet_size;
    const uint8_t *source = payload;
    size_t written = 0u;
    const uint8_t csrc_count = (uint8_t)(fuzz_byte(data, size, 0u) % (RTP_MAX_CSRC_COUNT + 1u));
    const size_t extension_size = (size_t)(fuzz_byte(data, size, 1u) & 63u) * 4u;
    const size_t payload_size = fuzz_byte(data, size, 2u);

    for (size_t index = 0u; index < RTP_MAX_CSRC_COUNT; ++index)
    {
        csrcs[index] = fuzz_u32(data, size, 3u + index * 4u);
    }
    for (size_t index = 0u; index < sizeof(extension); ++index)
    {
        extension[index] = fuzz_byte(data, size, 64u + index);
    }
    for (size_t index = 0u; index < sizeof(payload); ++index)
    {
        payload[index] = fuzz_byte(data, size, 320u + index);
    }

    input.csrcs = csrc_count == 0u ? NULL : csrcs;
    input.extension_data = extension_size == 0u ? NULL : extension;
    input.csrc_count = csrc_count;
    input.extension_size = extension_size;
    input.timestamp = fuzz_u32(data, size, 575u);
    input.ssrc = fuzz_u32(data, size, 579u);
    input.sequence_number = fuzz_u16(data, size, 583u);
    input.extension_profile = fuzz_u16(data, size, 585u);
    input.payload_type = fuzz_byte(data, size, 587u) & RTP_MAX_PAYLOAD_TYPE;
    input.marker = fuzz_byte(data, size, 588u);
    input.extension_present = fuzz_byte(data, size, 589u);
    input.padding_size = fuzz_byte(data, size, 590u);
    if (input.extension_present == 0u)
    {
        input.extension_size = 0u;
        input.extension_profile = 0u;
    }

    assert(rtp_header_size(&input, &header_size) == RTP_STATUS_OK);
    packet_size = header_size + payload_size + input.padding_size;
    if (input.payload_type >= RTP_FIRST_RESERVED_PAYLOAD_TYPE &&
        input.payload_type <= RTP_LAST_RESERVED_PAYLOAD_TYPE)
    {
        written = 0xfeedfaceu;
        assert(rtp_packet_write(&input, payload, payload_size, output, sizeof(output), &written) ==
               RTP_STATUS_RESERVED_PAYLOAD_TYPE);
        assert(written == 0xfeedfaceu);
        return;
    }
    /* One byte too few, then a payload that starts anywhere in the output. */
    assert(rtp_packet_write(&input, payload, payload_size, output, packet_size - 1u, &written) ==
           RTP_STATUS_BUFFER_TOO_SMALL);
    if ((fuzz_byte(data, size, 591u) & 1u) != 0u)
    {
        uint8_t *moved =
            output + fuzz_u16(data, size, 592u) % (sizeof(output) - sizeof(payload) + 1u);

        memcpy(moved, payload, payload_size);
        source = moved;
    }
    assert(rtp_packet_write(&input, source, payload_size, output, packet_size, &written) ==
           RTP_STATUS_OK);
    assert(written == packet_size);
    {
        /* The header alone differs only in the P bit. */
        rtp_header unpadded = input;
        uint8_t header[FUZZ_OUTPUT_SIZE];

        unpadded.padding_size = 0u;
        assert(rtp_header_write(&unpadded, header, header_size, &written) == RTP_STATUS_OK);
        assert(written == header_size && header[0] == (output[0] & 0xdfu));
        assert(memcmp(header + 1u, output + 1u, header_size - 1u) == 0);
    }
    assert(rtp_packet_parse(output, packet_size, &view) == RTP_STATUS_OK);
    assert(view.payload == output + header_size);
    assert(view.csrc_count == input.csrc_count);
    assert(view.extension_present == (uint8_t)(input.extension_present != 0u));
    assert(view.extension_size == input.extension_size);
    assert(view.payload_size == payload_size);
    assert(view.timestamp == input.timestamp);
    assert(view.ssrc == input.ssrc);
    assert(view.sequence_number == input.sequence_number);
    assert(view.extension_profile == input.extension_profile);
    assert(view.payload_type == input.payload_type);
    assert(view.marker == (uint8_t)(input.marker != 0u));
    assert(view.padding_size == input.padding_size);
    assert((input.extension_present == 0u) == (view.extension_data == NULL));
    if (input.extension_size != 0u)
    {
        assert(memcmp(view.extension_data, extension, input.extension_size) == 0);
    }
    assert(memcmp(view.payload, payload, payload_size) == 0);
    for (size_t index = 0u; index < input.csrc_count; ++index)
    {
        uint32_t csrc = 0u;
        assert(rtp_packet_view_csrc(&view, index, &csrc) == RTP_STATUS_OK);
        assert(csrc == csrcs[index]);
    }
}

/* Every element lies inside the extension, and reading ends. */
static void read_elements(const rtp_packet_view *view)
{
    rtp_extension_element element;
    rtp_status status;
    size_t cursor = 0u;
    size_t previous = 0u;

    while ((status = rtp_packet_view_next_element(view, &cursor, &element)) == RTP_STATUS_OK)
    {
        assert(element.id != 0u);
        assert(cursor > previous && cursor <= view->extension_size);
        assert(element.data + element.size == view->extension_data + cursor);
        assert(element.size < cursor - previous);
        previous = cursor;
    }
    assert(cursor == previous);
    assert(status == RTP_STATUS_NO_MORE_ELEMENTS || status == RTP_STATUS_MALFORMED_PACKET ||
           status == RTP_STATUS_UNSUPPORTED_PROFILE);
}

/* Reads the input as the elements of an extension. The packet ends with them, in an allocation of
 * its own, so AddressSanitizer sees any read past the end. */
static void fuzz_elements(uint16_t profile, const uint8_t *data, size_t size)
{
    const size_t extension_size = size / 4u <= UINT16_MAX ? size / 4u * 4u : 0u;
    const size_t datagram_size = RTP_FIXED_HEADER_SIZE + 4u + extension_size;
    uint8_t *datagram = calloc(1u, datagram_size);
    rtp_packet_view view;

    assert(datagram != NULL);
    datagram[0] = 0x90u;
    datagram[12] = (uint8_t)(profile >> 8u);
    datagram[13] = (uint8_t)(profile & 0xffu);
    datagram[14] = (uint8_t)(extension_size / 4u >> 8u);
    datagram[15] = (uint8_t)(extension_size / 4u & 0xffu);
    if (extension_size != 0u)
    {
        memcpy(datagram + 16u, data, extension_size);
    }
    assert(rtp_packet_parse(datagram, datagram_size, &view) == RTP_STATUS_OK);
    read_elements(&view);
    free(datagram);
}

/* Elements written in either form read back unchanged. */
static void fuzz_extension_round_trip(const uint8_t *data, size_t size)
{
    static const uint8_t filler[RTP_EXTENSION_ONE_BYTE_MAX_ELEMENT_SIZE];
    rtp_extension_element elements[16];
    uint8_t datagram[RTP_FIXED_HEADER_SIZE + 4u +
                     16u * (2u + RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE) + 3u];
    rtp_header header = {0};
    rtp_packet_view view;
    size_t cursor = 0u;
    rtp_extension_element element;
    const int two_byte = (fuzz_byte(data, size, 0u) & 1u) != 0u;
    const uint16_t profile =
        two_byte ? (uint16_t)(RTP_EXTENSION_PROFILE_TWO_BYTE | (fuzz_byte(data, size, 1u) & 0x0fu))
                 : (uint16_t)RTP_EXTENSION_PROFILE_ONE_BYTE;
    const size_t count = fuzz_byte(data, size, 2u) % 17u;
    size_t header_size = 0u;
    size_t written = 0u;

    for (size_t index = 0u; index < count; ++index)
    {
        const uint8_t id = fuzz_byte(data, size, 3u + index * 2u);
        const uint8_t length = fuzz_byte(data, size, 4u + index * 2u);

        elements[index].data = size == 0u ? NULL : data;
        if (two_byte)
        {
            elements[index].id = id == 0u ? 1u : id;
            elements[index].size = size == 0u ? 0u : length % (size + 1u);
        }
        else
        {
            elements[index].id = (uint8_t)(id % RTP_EXTENSION_ONE_BYTE_MAX_ID + 1u);
            elements[index].size = (size_t)(length % RTP_EXTENSION_ONE_BYTE_MAX_ELEMENT_SIZE) + 1u;
            if (size < elements[index].size)
            {
                elements[index].data = filler;
            }
        }
    }

    header.extension_present = 1u;
    header.extension_profile = profile;
    header.extension_elements = elements;
    header.extension_element_count = count;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(rtp_header_write(&header, datagram, sizeof(datagram), &written) == RTP_STATUS_OK);
    assert(written == header_size);
    assert(rtp_packet_parse(datagram, written, &view) == RTP_STATUS_OK);
    /* The elements sit back to back, so each one's data follows its header, even with size 0. */
    for (size_t index = 0u, position = 0u; index < count; ++index)
    {
        position += two_byte ? 2u : 1u;
        assert(rtp_packet_view_next_element(&view, &cursor, &element) == RTP_STATUS_OK);
        assert(element.id == elements[index].id && element.size == elements[index].size);
        assert(element.data == view.extension_data + position);
        assert(element.size == 0u || memcmp(element.data, elements[index].data, element.size) == 0);
        position += element.size;
    }
    assert(rtp_packet_view_next_element(&view, &cursor, &element) == RTP_STATUS_NO_MORE_ELEMENTS);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    rtp_packet_view packet = {0};

    if (rtp_packet_parse(data, size, &packet) == RTP_STATUS_OK)
    {
        assert(packet.payload_type < RTP_FIRST_RESERVED_PAYLOAD_TYPE ||
               packet.payload_type > RTP_LAST_RESERVED_PAYLOAD_TYPE);
        assert((packet.csrc_count == 0u) == (packet.csrc_data == NULL));
        assert((packet.extension_present == 0u) == (packet.extension_data == NULL));
        assert(packet.payload >= data && packet.payload_size <= size &&
               (size_t)(packet.payload - data) <= size - packet.payload_size);
        for (size_t index = 0u; index < packet.csrc_count; ++index)
        {
            uint32_t csrc;
            assert(rtp_packet_view_csrc(&packet, index, &csrc) == RTP_STATUS_OK);
        }
        read_elements(&packet);
    }
    fuzz_elements(RTP_EXTENSION_PROFILE_ONE_BYTE, data, size);
    fuzz_elements(RTP_EXTENSION_PROFILE_TWO_BYTE, data, size);
    fuzz_elements(RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX, data, size);
    fuzz_elements(RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX, data, size);
    fuzz_extension_round_trip(data, size);
    fuzz_writer(data, size);
    return 0;
}
