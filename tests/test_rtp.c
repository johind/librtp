/* SPDX-License-Identifier: Apache-2.0 */
#include <rtp/rtp.h>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>
#include <string.h>

/* The start of the first and last packet of a 16-packet JPEG XS frame, written by hand: the RTP
 * header and the RFC 9134 payload header. */
static const uint8_t frame_first_packet[] = {
    0x80u, 0x60u, 0x04u, 0xd2u, 0x00u, 0x01u, 0x5fu, 0x90u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x82u, 0x40u, 0x00u, 0x00u,
};
static const uint8_t frame_last_packet[] = {
    0x80u, 0xe0u, 0x04u, 0xe1u, 0x00u, 0x01u, 0x5fu, 0x90u,
    0x00u, 0x00u, 0x00u, 0x00u, 0xa2u, 0x40u, 0x00u, 0x0fu,
};
static const uint8_t wire_feature_packet[] = {
    0xb1u, 0xfeu, 0x12u, 0x34u, 0x01u, 0x02u, 0x03u, 0x04u, 0xa0u, 0xb0u,
    0xc0u, 0xd0u, 0x11u, 0x22u, 0x33u, 0x44u, 0xbeu, 0xdeu, 0x00u, 0x01u,
    0x11u, 0xaau, 0xbbu, 0x00u, 0xdeu, 0xadu, 0x00u, 0x00u, 0x03u,
};

static void test_wire_feature_fixture(void)
{
    const uint32_t csrcs[] = {0x11223344u};
    /* RFC 8285 one-byte form: ID 1 with two data bytes, then one padding byte. */
    const uint8_t extension[] = {0x11u, 0xaau, 0xbbu, 0x00u};
    const uint8_t payload[] = {0xdeu, 0xadu};
    rtp_header header = {0};
    rtp_packet_view view;
    uint8_t output[sizeof(wire_feature_packet)];
    uint32_t csrc = 0u;
    size_t header_size = 0u;
    size_t written = 0u;

    header.csrcs = csrcs;
    header.extension_data = extension;
    header.csrc_count = 1u;
    header.extension_size = sizeof(extension);
    header.timestamp = 0x01020304u;
    header.ssrc = 0xa0b0c0d0u;
    header.sequence_number = 0x1234u;
    header.extension_profile = 0xBEDEu;
    header.payload_type = 126u;
    header.marker = 1u;
    header.extension_present = 1u;
    header.padding_size = 3u;

    assert(rtp_packet_write(&header, payload, sizeof(payload), output, sizeof(output), &written) ==
           RTP_STATUS_OK);
    assert(written == sizeof(wire_feature_packet));
    assert(memcmp(output, wire_feature_packet, sizeof(output)) == 0);

    /* The header alone is the part of the packet before the payload. It cannot announce padding. */
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 24u);
    memset(output, 0xa5, sizeof(output));
    written = 0xfeedfaceu;
    assert(rtp_header_write(&header, output, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(written == 0xfeedfaceu && output[0] == 0xa5u);
    header.padding_size = 0u;
    assert(rtp_header_write(&header, output, header_size, &written) == RTP_STATUS_OK);
    assert(written == header_size && output[0] == 0x91u);
    assert(memcmp(output + 1u, wire_feature_packet + 1u, written - 1u) == 0);
    assert(output[written] == 0xa5u);

    assert(rtp_packet_parse(wire_feature_packet, sizeof(wire_feature_packet), &view) ==
           RTP_STATUS_OK);
    assert(view.csrc_count == 1u);
    assert(view.extension_present == 1u);
    assert(view.extension_profile == 0xBEDEu);
    assert(view.extension_size == sizeof(extension));
    assert(view.payload_size == sizeof(payload));
    assert(view.timestamp == 0x01020304u);
    assert(view.ssrc == 0xa0b0c0d0u);
    assert(view.sequence_number == 0x1234u);
    assert(view.payload_type == 126u);
    assert(view.marker == 1u);
    assert(view.padding_size == 3u);
    assert(rtp_packet_view_csrc(&view, 0u, &csrc) == RTP_STATUS_OK);
    assert(csrc == csrcs[0]);
    assert(memcmp(view.extension_data, extension, sizeof(extension)) == 0);
    assert(memcmp(view.payload, payload, sizeof(payload)) == 0);
}

static void test_maximum_extension_size(void)
{
    static uint8_t input[RTP_FIXED_HEADER_SIZE + 4u + (size_t)UINT16_MAX * 4u];
    static uint8_t output[sizeof(input)];
    rtp_header header = {0};
    rtp_packet_view view;
    size_t written = 0u;

    input[0] = 0x90u;
    input[14u] = 0xffu;
    input[15u] = 0xffu;
    assert(rtp_packet_parse(input, sizeof(input), &view) == RTP_STATUS_OK);
    assert(view.extension_size == (size_t)UINT16_MAX * 4u);
    assert(view.payload_size == 0u && view.payload == input + sizeof(input));

    /* Writing it back gives the same bytes. */
    header.extension_present = 1u;
    header.extension_data = view.extension_data;
    header.extension_size = view.extension_size;
    memset(output, 0xa5, sizeof(output));
    assert(rtp_header_write(&header, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == sizeof(output) && memcmp(output, input, sizeof(output)) == 0);
}

/* Writes the fields of a parsed packet and checks that the original bytes come back. */
static void expect_rewrite(const rtp_packet_view *view, const uint8_t *bytes, size_t size)
{
    rtp_header header = {0};
    uint8_t output[64];
    size_t written = 0u;

    assert(view->csrc_count == 0u && view->extension_present == 0u);
    header.timestamp = view->timestamp;
    header.ssrc = view->ssrc;
    header.sequence_number = view->sequence_number;
    header.payload_type = view->payload_type;
    header.marker = view->marker;
    header.padding_size = view->padding_size;
    assert(rtp_packet_write(&header, view->payload, view->payload_size, output, sizeof(output),
                            &written) == RTP_STATUS_OK);
    assert(written == size && memcmp(output, bytes, size) == 0);
}

static void test_frame_packets(void)
{
    rtp_packet_view packet;

    assert(rtp_packet_parse(frame_first_packet, sizeof(frame_first_packet), &packet) ==
           RTP_STATUS_OK);
    assert(packet.csrc_count == 0u);
    assert(packet.extension_present == 0u);
    assert(packet.extension_profile == 0u && packet.extension_data == NULL);
    assert(packet.csrc_data == NULL);
    assert(packet.padding_size == 0u);
    assert(packet.payload_type == 96u);
    assert(packet.marker == 0u);
    assert(packet.sequence_number == 1234u);
    assert(packet.timestamp == 90000u);
    assert(packet.ssrc == 0u);
    assert(packet.payload_size == 4u);
    assert(memcmp(packet.payload, frame_first_packet + RTP_FIXED_HEADER_SIZE, 4u) == 0);
    expect_rewrite(&packet, frame_first_packet, sizeof(frame_first_packet));

    assert(rtp_packet_parse(frame_last_packet, sizeof(frame_last_packet), &packet) ==
           RTP_STATUS_OK);
    assert(packet.payload_type == 96u);
    assert(packet.marker == 1u);
    assert(packet.sequence_number == 1249u);
    assert(packet.timestamp == 90000u);
    assert(packet.payload_size == 4u);
    assert(memcmp(packet.payload, frame_last_packet + RTP_FIXED_HEADER_SIZE, 4u) == 0);
    expect_rewrite(&packet, frame_last_packet, sizeof(frame_last_packet));
}

static void test_csrc_counts(void)
{
    const uint32_t csrcs[RTP_MAX_CSRC_COUNT] = {
        0x01020304u, 0x11121314u, 0x21222324u, 0x31323334u, 0x41424344u,
        0x51525354u, 0x61626364u, 0x71727374u, 0x81828384u, 0x91929394u,
        0xa1a2a3a4u, 0xb1b2b3b4u, 0xc1c2c3c4u, 0xd1d2d3d4u, 0xe1e2e3e4u,
    };
    const uint8_t payload[] = {0x55u};
    uint8_t output[128];

    for (size_t count = 0u; count <= RTP_MAX_CSRC_COUNT; ++count)
    {
        rtp_header header = {0};
        rtp_packet_view view;
        size_t written = 0u;

        header.csrcs = count == 0u ? NULL : csrcs;
        header.csrc_count = (uint8_t)count;
        assert(rtp_packet_write(&header, payload, sizeof(payload), output, sizeof(output),
                                &written) == RTP_STATUS_OK);
        assert(written == RTP_FIXED_HEADER_SIZE + count * 4u + sizeof(payload));
        assert(rtp_packet_parse(output, written, &view) == RTP_STATUS_OK);
        assert(view.csrc_count == count);
        for (size_t index = 0u; index < count; ++index)
        {
            uint32_t csrc = 0u;
            assert(rtp_packet_view_csrc(&view, index, &csrc) == RTP_STATUS_OK);
            assert(csrc == csrcs[index]);
        }
    }
}

static void test_extension_padding_and_empty_payload(void)
{
    /* RFC 8285 two-byte form: ID 1 with two data bytes, ID 2 with none, then two padding
     * bytes. */
    const uint8_t extension[] = {0x01u, 0x02u, 0xaau, 0xbbu, 0x02u, 0x00u, 0x00u, 0x00u};
    const uint8_t payload[] = {9u, 10u, 11u};
    rtp_header header = {0};
    rtp_packet_view view;
    uint8_t output[64];
    size_t written = 0u;

    header.extension_data = extension;
    header.extension_size = sizeof(extension);
    header.extension_profile = 0x1000u;
    header.extension_present = 2u; /* Any nonzero value sets a flag. */
    header.padding_size = 4u;
    header.payload_type = RTP_MAX_PAYLOAD_TYPE;
    header.marker = 0xffu;
    header.sequence_number = UINT16_MAX;
    header.timestamp = UINT32_MAX;
    header.ssrc = 0x10203040u;

    memset(output, 0xa5, sizeof(output));
    assert(rtp_packet_write(&header, payload, sizeof(payload), output, sizeof(output), &written) ==
           RTP_STATUS_OK);
    assert(written == 31u && output[31] == 0xa5u);
    assert(output[0] == 0xb0u);
    assert(output[1] == 0xffu);
    assert(memcmp(output + 16u, extension, sizeof(extension)) == 0);
    assert(memcmp(output + 24u, payload, sizeof(payload)) == 0);
    assert(output[27u] == 0u && output[28u] == 0u && output[29u] == 0u && output[30u] == 4u);
    assert(rtp_packet_parse(output, written, &view) == RTP_STATUS_OK);
    assert(view.extension_present == 1u);
    assert(view.extension_profile == 0x1000u);
    assert(view.extension_size == sizeof(extension));
    assert(memcmp(view.extension_data, extension, sizeof(extension)) == 0);
    assert(view.payload_size == sizeof(payload));
    assert(view.padding_size == 4u);
    assert(view.payload_type == RTP_MAX_PAYLOAD_TYPE);
    assert(view.marker == 1u);
    assert(view.sequence_number == UINT16_MAX);
    assert(view.timestamp == UINT32_MAX);
    assert(view.ssrc == 0x10203040u);

    header.extension_data = NULL;
    header.extension_size = 0u;
    header.padding_size = 0u;
    header.extension_profile = 0xBEDEu;
    header.sequence_number = 0u;
    assert(rtp_packet_write(&header, NULL, 0u, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == 16u);
    assert(rtp_packet_parse(output, written, &view) == RTP_STATUS_OK);
    assert(view.extension_present == 1u);
    assert(view.extension_size == 0u && view.extension_data == output + 16u);
    assert(view.payload_size == 0u && view.payload == output + 16u);
    assert(view.padding_size == 0u);
    assert(view.sequence_number == 0u);
}

/* Parsing fails with this status and leaves the view unchanged. */
static void expect_parse_fails(const uint8_t *input, size_t size, rtp_status status)
{
    rtp_packet_view view;
    rtp_packet_view before;

    memset(&view, 0xa5, sizeof(view));
    before = view;
    assert(rtp_packet_parse(input, size, &view) == status);
    assert(memcmp(&view, &before, sizeof(view)) == 0);
}

static void test_malformed_packets(void)
{
    uint8_t input[32] = {0};
    rtp_packet_view view;

    input[0] = 0x80u;
    for (size_t size = 0u; size < RTP_FIXED_HEADER_SIZE; ++size)
    {
        expect_parse_fails(input, size, RTP_STATUS_TRUNCATED_INPUT);
    }

    memset(input, 0, sizeof(input));
    input[0] = 0x82u;
    for (size_t size = RTP_FIXED_HEADER_SIZE; size < RTP_FIXED_HEADER_SIZE + 8u; ++size)
    {
        expect_parse_fails(input, size, RTP_STATUS_TRUNCATED_INPUT);
    }

    /* The datagram ends inside the four-byte extension header. */
    memset(input, 0, sizeof(input));
    input[0] = 0x90u;
    for (size_t size = RTP_FIXED_HEADER_SIZE; size < RTP_FIXED_HEADER_SIZE + 4u; ++size)
    {
        expect_parse_fails(input, size, RTP_STATUS_TRUNCATED_INPUT);
    }

    input[14u] = 0xffu;
    input[15u] = 0xffu;
    expect_parse_fails(input, 16u, RTP_STATUS_TRUNCATED_INPUT);
    /* One word of extension, but only three of its bytes. */
    input[14u] = 0u;
    input[15u] = 1u;
    expect_parse_fails(input, 19u, RTP_STATUS_TRUNCATED_INPUT);
    assert(rtp_packet_parse(input, 20u, &view) == RTP_STATUS_OK);

    memset(input, 0, sizeof(input));
    input[0] = 0xa0u;
    expect_parse_fails(input, RTP_FIXED_HEADER_SIZE, RTP_STATUS_TRUNCATED_INPUT);
    input[12u] = 0u;
    expect_parse_fails(input, RTP_FIXED_HEADER_SIZE + 1u, RTP_STATUS_MALFORMED_PACKET);
    input[12u] = 2u;
    expect_parse_fails(input, RTP_FIXED_HEADER_SIZE + 1u, RTP_STATUS_MALFORMED_PACKET);
    input[13u] = 2u;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE + 2u, &view) == RTP_STATUS_OK);

    /* Padding counts only bytes after the extension, and may cover all of them. RFC 3550
     * Appendix A.1 suggests a smaller count, but Section 5.1 does not require a payload. */
    memset(input, 0, sizeof(input));
    input[0] = 0xb0u;
    input[15u] = 1u;
    input[23u] = 5u;
    expect_parse_fails(input, 24u, RTP_STATUS_MALFORMED_PACKET);
    input[23u] = 4u;
    assert(rtp_packet_parse(input, 24u, &view) == RTP_STATUS_OK);
    assert(view.extension_size == 4u && view.payload_size == 0u);
    assert(view.payload == input + 20u);
    assert(view.padding_size == 4u);

    {
        const uint8_t versions[] = {0u, 1u, 3u};
        for (size_t index = 0u; index < sizeof(versions); ++index)
        {
            input[0] = (uint8_t)(versions[index] << 6u);
            expect_parse_fails(input, RTP_FIXED_HEADER_SIZE, RTP_STATUS_UNSUPPORTED_VERSION);
        }
    }

    {
        const uint8_t csrc_bytes[4] = {1u, 2u, 3u, 4u};
        uint32_t csrc = 0xdeadbeefu;

        memset(&view, 0, sizeof(view));
        assert(rtp_packet_view_csrc(&view, 0u, &csrc) == RTP_STATUS_FIELD_OUT_OF_RANGE);
        assert(csrc == 0xdeadbeefu);

        view.csrc_count = 1u;
        view.csrc_data = csrc_bytes;
        assert(rtp_packet_view_csrc(&view, 0u, NULL) == RTP_STATUS_INVALID_ARGUMENT);
        assert(rtp_packet_view_csrc(&view, 0u, &csrc) == RTP_STATUS_OK);
        assert(csrc == 0x01020304u);
    }
}

static void test_reserved_payload_types(void)
{
    rtp_header header = {0};
    rtp_packet_view view;
    uint8_t input[28] = {0x80u};
    uint8_t output[32];
    uint8_t output_before[sizeof(output)];
    size_t written = 0xfeedfaceu;

    memset(output, 0xa5, sizeof(output));
    memcpy(output_before, output, sizeof(output));

    for (uint8_t payload_type = 72u; payload_type <= 76u; ++payload_type)
    {
        for (uint8_t marker = 0u; marker <= 1u; ++marker)
        {
            header.payload_type = payload_type;
            header.marker = marker;
            assert(rtp_header_write(&header, output, sizeof(output), &written) ==
                   RTP_STATUS_RESERVED_PAYLOAD_TYPE);
            assert(rtp_packet_write(&header, NULL, 0u, output, sizeof(output), &written) ==
                   RTP_STATUS_RESERVED_PAYLOAD_TYPE);
            assert(memcmp(output, output_before, sizeof(output)) == 0);
            assert(written == 0xfeedfaceu);

            input[1] = (uint8_t)((marker != 0u ? 0x80u : 0u) | payload_type);
            expect_parse_fails(input, sizeof(input), RTP_STATUS_RESERVED_PAYLOAD_TYPE);
        }
    }

    /* The start of an RTCP sender report (RFC 3550 Section 6.4.1): V=2, RC=0, PT=200, length 6.
     * A BYE for one source (Section 6.6) is only 8 bytes, shorter than any RTP packet. */
    {
        const uint8_t sender_report[28] = {0x80u, 200u, 0x00u, 0x06u};
        const uint8_t bye[8] = {0x81u, 203u, 0x00u, 0x01u, 0x12u, 0x34u, 0x56u, 0x78u};

        expect_parse_fails(sender_report, sizeof(sender_report), RTP_STATUS_RESERVED_PAYLOAD_TYPE);
        expect_parse_fails(bye, sizeof(bye), RTP_STATUS_RESERVED_PAYLOAD_TYPE);
    }

    /* The neighbours of the reserved range are ordinary payload types. */
    for (uint8_t payload_type = 71u; payload_type <= 77u;
         payload_type = (uint8_t)(payload_type + 6u))
    {
        header.payload_type = payload_type;
        assert(rtp_header_write(&header, output, sizeof(output), &written) == RTP_STATUS_OK);
        assert(rtp_packet_parse(output, written, &view) == RTP_STATUS_OK);
        assert(view.payload_type == payload_type);
    }
}

static void test_header_size(void)
{
    rtp_header header = {0};
    size_t header_size = 0u;

    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 12u);
    header.extension_present = 1u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 16u);

    /* Works before the CSRCs and the extension exist, and ignores fields that do not change the
     * size. */
    header.csrc_count = 2u;
    header.extension_size = 8u;
    header.padding_size = 7u;
    header.payload_type = 72u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 12u + 8u + 4u + 8u);

    /* So do elements without data: 1 + 16 and 1 + 3 bytes, padded to 24. */
    {
        const rtp_extension_element elements[] = {{1u, NULL, 16u}, {2u, NULL, 3u}};

        header.extension_size = 0u;
        header.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
        header.extension_elements = elements;
        header.extension_element_count = 2u;
        assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
        assert(header_size == 12u + 8u + 4u + 24u);
        header.extension_elements = NULL;
        header.extension_element_count = 0u;
        header.extension_profile = 0u;
    }

    /* The extension length field counts 32-bit words in 16 bits. */
    header.extension_size = 65535u * 4u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 12u + 8u + 4u + 65535u * 4u);

    header_size = 123u;
    header.extension_size = 65536u * 4u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
    header.extension_size = SIZE_MAX - 3u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
    for (size_t misaligned = 5u; misaligned < 8u; ++misaligned)
    {
        header.extension_size = misaligned;
        assert(rtp_header_size(&header, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    }
    header.extension_size = 4u;
    header.extension_present = 0u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    header.extension_size = 0u;
    header.csrc_count = 16u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
    assert(rtp_header_size(&header, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_header_size(NULL, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    assert(header_size == 123u);
}

/* Both writers refuse the header with this status and write nothing. */
static void expect_write_fails(const rtp_header *header, size_t capacity, rtp_status status)
{
    uint8_t output[64];
    uint8_t before[sizeof(output)];
    size_t written = 0xfeedfaceu;

    assert(capacity <= sizeof(output));
    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    assert(rtp_header_write(header, output, capacity, &written) == status);
    assert(rtp_packet_write(header, NULL, 0u, output, capacity, &written) == status);
    assert(memcmp(output, before, sizeof(output)) == 0);
    assert(written == 0xfeedfaceu);
}

static void test_write_errors(void)
{
    const uint32_t csrcs[RTP_MAX_CSRC_COUNT + 1u] = {0};
    const uint8_t extension[8] = {0};
    const uint8_t payload[4] = {5u, 6u, 7u, 8u};
    rtp_header valid = {0};
    rtp_header header;
    uint8_t output[64];
    uint8_t before[sizeof(output)];
    size_t written = 0xfeedfaceu;

    valid.csrcs = csrcs;
    valid.csrc_count = 1u;
    valid.extension_present = 1u;
    valid.extension_data = extension;
    valid.extension_size = 4u;

    header = valid;
    header.csrc_count = 16u;
    expect_write_fails(&header, 64u, RTP_STATUS_FIELD_OUT_OF_RANGE);
    header = valid;
    header.payload_type = 128u;
    expect_write_fails(&header, 64u, RTP_STATUS_FIELD_OUT_OF_RANGE);
    header = valid;
    header.extension_size = 65536u * 4u;
    expect_write_fails(&header, 64u, RTP_STATUS_FIELD_OUT_OF_RANGE);
    header = valid;
    header.extension_size = 6u;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    header = valid;
    header.extension_present = 0u;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    header.extension_size = 0u;
    header.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    header = valid;
    header.csrcs = NULL;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    header = valid;
    header.extension_data = NULL;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    /* The header takes 12 + 4 + 4 + 4 bytes. */
    for (size_t capacity = 0u; capacity < 24u; ++capacity)
    {
        expect_write_fails(&valid, capacity, RTP_STATUS_BUFFER_TOO_SMALL);
    }

    /* A whole packet needs room for the payload and the padding too: 24 + 4 + 3 bytes. */
    header = valid;
    header.padding_size = 3u;
    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    for (size_t capacity = 0u; capacity < 31u; ++capacity)
    {
        assert(rtp_packet_write(&header, payload, sizeof(payload), output, capacity, &written) ==
               RTP_STATUS_BUFFER_TOO_SMALL);
    }
    /* Sizes whose sum does not fit in size_t. */
    for (size_t excess = 0u; excess < 40u; ++excess) /* Past the header and the padding. */
    {
        assert(rtp_packet_write(&header, payload, SIZE_MAX - excess, output, sizeof(output),
                                &written) == RTP_STATUS_BUFFER_TOO_SMALL);
    }
    /* A null pointer is reported before the fields are checked. */
    header.payload_type = 72u;
    assert(rtp_packet_write(NULL, payload, 4u, output, 64u, &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_write(&header, NULL, 4u, output, 64u, &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_write(&header, payload, 4u, NULL, 64u, &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_write(&header, payload, 4u, output, 64u, NULL) ==
           RTP_STATUS_INVALID_ARGUMENT);
    header.padding_size = 0u; /* Padding would be refused with the same status. */
    assert(rtp_header_write(NULL, output, 64u, &written) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_header_write(&header, NULL, 64u, &written) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_header_write(&header, output, 64u, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    header.padding_size = 3u;
    assert(memcmp(output, before, sizeof(output)) == 0);
    assert(written == 0xfeedfaceu);

    header.payload_type = 0u;
    assert(rtp_packet_write(&header, payload, sizeof(payload), output, 31u, &written) ==
           RTP_STATUS_OK);
    assert(written == 31u);
}

/* CSRCs and extension data cannot come from the bytes a call writes, but may touch them. */
static void test_write_rejects_overlapping_fields(void)
{
    const uint8_t payload[4] = {1u, 2u, 3u, 4u};
    uint32_t storage[16];
    uint32_t before[16];
    uint8_t *buffer = (uint8_t *)storage;
    rtp_header header = {0};
    size_t written = 0xfeedfaceu;

    memset(storage, 0xa5, sizeof(storage));
    memcpy(before, storage, sizeof(storage));

    /* The header takes bytes 0-15, and the packet 0-19. */
    header.csrc_count = 1u;
    for (size_t index = 0u; index < 4u; ++index)
    {
        header.csrcs = storage + index;
        assert(rtp_header_write(&header, buffer, sizeof(storage), &written) ==
               RTP_STATUS_INVALID_ARGUMENT);
    }
    header.csrcs = storage + 4u;
    assert(rtp_packet_write(&header, payload, 4u, buffer, sizeof(storage), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    header.csrc_count = 0u;
    header.extension_present = 1u;
    header.extension_size = 4u;
    header.extension_data = buffer + 19u;
    assert(rtp_header_write(&header, buffer, sizeof(storage), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    header.extension_data = buffer + 23u;
    assert(rtp_packet_write(&header, payload, 4u, buffer, sizeof(storage), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    header.extension_data = buffer + 27u; /* The last of four padding bytes. */
    header.padding_size = 4u;
    assert(rtp_packet_write(&header, payload, 4u, buffer, sizeof(storage), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    header.padding_size = 0u;
    {
        /* The second element's data is the last byte of the 20-byte header. */
        const rtp_extension_element elements[] = {{1u, payload, 1u}, {2u, buffer + 19u, 1u}};

        header.extension_size = 0u;
        header.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
        header.extension_elements = elements;
        header.extension_element_count = 2u;
        assert(rtp_header_write(&header, buffer, sizeof(storage), &written) ==
               RTP_STATUS_INVALID_ARGUMENT);
        header.extension_elements = NULL;
        header.extension_element_count = 0u;
        header.extension_size = 4u;
    }
    assert(memcmp(storage, before, sizeof(storage)) == 0);
    assert(written == 0xfeedfaceu);

    /* Right behind the bytes written, and right before them. */
    header.extension_data = buffer + 24u;
    assert(rtp_packet_write(&header, payload, 4u, buffer, sizeof(storage), &written) ==
           RTP_STATUS_OK);
    assert(written == 24u && memcmp(buffer + 16u, buffer + 24u, 4u) == 0);
    header.extension_present = 0u;
    header.extension_profile = 0u;
    header.extension_size = 0u;
    header.csrc_count = 1u;
    header.csrcs = storage;
    storage[0] = 0x01020304u;
    assert(rtp_header_write(&header, buffer + 4u, 16u, &written) == RTP_STATUS_OK);
    assert(written == 16u && buffer[16] == 1u && buffer[19] == 4u);
}

/* The payload may start anywhere in the output, also under the header or the padding. */
static void test_write_moves_payload(void)
{
    const uint32_t csrcs[] = {0x01020304u};
    const uint8_t payload[] = {1u, 2u, 3u, 4u, 5u};
    const uint8_t expected[] = {
        0xa1u, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x01u, 0x02u, 0x03u, 0x04u, 0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x00u, 0x00u, 0x03u,
    };
    rtp_header header = {0};
    uint8_t output[40];
    size_t written = 0u;

    header.csrcs = csrcs;
    header.csrc_count = 1u;
    header.padding_size = 3u;
    header.payload_type = 96u;
    for (size_t offset = 0u; offset <= sizeof(output) - sizeof(payload); ++offset)
    {
        memset(output, 0xa5, sizeof(output));
        memcpy(output + offset, payload, sizeof(payload));
        assert(rtp_packet_write(&header, output + offset, sizeof(payload), output, sizeof(output),
                                &written) == RTP_STATUS_OK);
        assert(written == sizeof(expected) && memcmp(output, expected, written) == 0);
    }
}

static void test_parse_arguments(void)
{
    const uint8_t input[RTP_FIXED_HEADER_SIZE] = {0x80u};
    rtp_packet_view view;
    uint32_t csrc = 0u;

    assert(rtp_packet_parse(NULL, sizeof(input), &view) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_parse(input, sizeof(input), NULL) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_view_csrc(NULL, 0u, &csrc) == RTP_STATUS_INVALID_ARGUMENT);
}

/* Parses a packet with this extension into a view that stays valid until the next call. */
static rtp_packet_view parse_extension(uint16_t profile, const uint8_t *extension, size_t size)
{
    static uint8_t datagram[RTP_FIXED_HEADER_SIZE + 4u + 300u];
    rtp_packet_view view;

    assert(size % 4u == 0u && size <= 300u);
    memset(datagram, 0, sizeof(datagram));
    datagram[0] = 0x90u;
    datagram[12] = (uint8_t)(profile >> 8u);
    datagram[13] = (uint8_t)(profile & 0xffu);
    datagram[15] = (uint8_t)(size / 4u);
    memcpy(datagram + 16u, extension, size);
    assert(rtp_packet_parse(datagram, 16u + size, &view) == RTP_STATUS_OK);
    assert(view.extension_size == size);
    return view;
}

/* The element's data must sit at this offset in the extension, even when it has none. */
static void expect_element(const rtp_packet_view *view, size_t *cursor, uint8_t id, size_t offset,
                           size_t size)
{
    rtp_extension_element element = {0};

    assert(rtp_packet_view_next_element(view, cursor, &element) == RTP_STATUS_OK);
    assert(element.id == id);
    assert(element.size == size);
    assert(element.data == view->extension_data + offset);
    assert(*cursor == offset + size);
}

/* Reading fails with this status, again on a second try, and changes neither output. */
static void expect_no_element(const rtp_packet_view *view, size_t cursor, rtp_status status)
{
    const size_t cursor_before = cursor;
    rtp_extension_element element;
    rtp_extension_element before;

    memset(&element, 0xa5, sizeof(element));
    before = element;
    assert(rtp_packet_view_next_element(view, &cursor, &element) == status);
    assert(rtp_packet_view_next_element(view, &cursor, &element) == status);
    assert(cursor == cursor_before);
    assert(memcmp(&element, &before, sizeof(element)) == 0);
}

/* The headers of the plaintext packets in RFC 9335 Appendix A.1: PT 15, timestamp 0xdecafbad,
 * SSRC 0xcafebabe, and an extension holding ID 5 with the bytes 00 02, or nothing. Each is
 * followed by 16 payload bytes of 0xab. */
static const uint8_t rfc9335_one_byte[] = {
    0x90u, 0x0fu, 0x12u, 0x35u, 0xdeu, 0xcau, 0xfbu, 0xadu, 0xcau, 0xfeu,
    0xbau, 0xbeu, 0xbeu, 0xdeu, 0x00u, 0x01u, 0x51u, 0x00u, 0x02u, 0x00u,
};
static const uint8_t rfc9335_two_byte[] = {
    0x90u, 0x0fu, 0x12u, 0x36u, 0xdeu, 0xcau, 0xfbu, 0xadu, 0xcau, 0xfeu,
    0xbau, 0xbeu, 0x10u, 0x00u, 0x00u, 0x01u, 0x05u, 0x02u, 0x00u, 0x02u,
};
static const uint8_t rfc9335_one_byte_csrc[] = {
    0x92u, 0x0fu, 0x12u, 0x38u, 0xdeu, 0xcau, 0xfbu, 0xadu, 0xcau, 0xfeu,
    0xbau, 0xbeu, 0x00u, 0x01u, 0xe2u, 0x40u, 0x00u, 0x00u, 0xb2u, 0x6eu,
    0xbeu, 0xdeu, 0x00u, 0x01u, 0x51u, 0x00u, 0x02u, 0x00u,
};
static const uint8_t rfc9335_two_byte_csrc[] = {
    0x92u, 0x0fu, 0x12u, 0x39u, 0xdeu, 0xcau, 0xfbu, 0xadu, 0xcau, 0xfeu,
    0xbau, 0xbeu, 0x00u, 0x01u, 0xe2u, 0x40u, 0x00u, 0x00u, 0xb2u, 0x6eu,
    0x10u, 0x00u, 0x00u, 0x01u, 0x05u, 0x02u, 0x00u, 0x02u,
};
static const uint8_t rfc9335_empty_one_byte_csrc[] = {
    0x92u, 0x0fu, 0x12u, 0x3au, 0xdeu, 0xcau, 0xfbu, 0xadu, 0xcau, 0xfeu, 0xbau, 0xbeu,
    0x00u, 0x01u, 0xe2u, 0x40u, 0x00u, 0x00u, 0xb2u, 0x6eu, 0xbeu, 0xdeu, 0x00u, 0x00u,
};
static const uint8_t rfc9335_empty_two_byte_csrc[] = {
    0x92u, 0x0fu, 0x12u, 0x3bu, 0xdeu, 0xcau, 0xfbu, 0xadu, 0xcau, 0xfeu, 0xbau, 0xbeu,
    0x00u, 0x01u, 0xe2u, 0x40u, 0x00u, 0x00u, 0xb2u, 0x6eu, 0x10u, 0x00u, 0x00u, 0x00u,
};

static void test_rfc9335_vectors(void)
{
    static const struct
    {
        const uint8_t *header;
        size_t header_size;
        uint16_t profile;
        uint8_t csrc_count;
        uint8_t element_count;
    } vectors[] = {
        {rfc9335_one_byte, sizeof(rfc9335_one_byte), RTP_EXTENSION_PROFILE_ONE_BYTE, 0u, 1u},
        {rfc9335_two_byte, sizeof(rfc9335_two_byte), RTP_EXTENSION_PROFILE_TWO_BYTE, 0u, 1u},
        {rfc9335_one_byte_csrc, sizeof(rfc9335_one_byte_csrc), RTP_EXTENSION_PROFILE_ONE_BYTE, 2u,
         1u},
        {rfc9335_two_byte_csrc, sizeof(rfc9335_two_byte_csrc), RTP_EXTENSION_PROFILE_TWO_BYTE, 2u,
         1u},
        {rfc9335_empty_one_byte_csrc, sizeof(rfc9335_empty_one_byte_csrc),
         RTP_EXTENSION_PROFILE_ONE_BYTE, 2u, 0u},
        {rfc9335_empty_two_byte_csrc, sizeof(rfc9335_empty_two_byte_csrc),
         RTP_EXTENSION_PROFILE_TWO_BYTE, 2u, 0u},
    };
    const uint32_t csrcs[] = {0x0001e240u, 0x0000b26eu};
    const uint8_t element_data[] = {0x00u, 0x02u};
    const rtp_extension_element element = {5u, element_data, sizeof(element_data)};
    uint8_t payload[16];

    memset(payload, 0xab, sizeof(payload));
    for (size_t index = 0u; index < sizeof(vectors) / sizeof(vectors[0]); ++index)
    {
        uint8_t datagram[64];
        uint8_t output[64];
        const size_t datagram_size = vectors[index].header_size + sizeof(payload);
        rtp_packet_view view;
        rtp_header header = {0};
        size_t cursor = 0u;
        size_t written = 0u;

        memcpy(datagram, vectors[index].header, vectors[index].header_size);
        memcpy(datagram + vectors[index].header_size, payload, sizeof(payload));

        assert(rtp_packet_parse(datagram, datagram_size, &view) == RTP_STATUS_OK);
        assert(view.payload_type == 15u && view.marker == 0u);
        assert(view.timestamp == 0xdecafbadu && view.ssrc == 0xcafebabeu);
        assert(view.csrc_count == vectors[index].csrc_count);
        assert(view.extension_present == 1u);
        assert(view.extension_profile == vectors[index].profile);
        assert(view.payload_size == sizeof(payload) && view.padding_size == 0u);
        assert(memcmp(view.payload, payload, sizeof(payload)) == 0);
        for (size_t csrc_index = 0u; csrc_index < view.csrc_count; ++csrc_index)
        {
            uint32_t csrc = 0u;
            assert(rtp_packet_view_csrc(&view, csrc_index, &csrc) == RTP_STATUS_OK);
            assert(csrc == csrcs[csrc_index]);
        }
        if (vectors[index].element_count != 0u)
        {
            /* The element's data follows its header: one byte or two. */
            const size_t offset =
                view.extension_profile == RTP_EXTENSION_PROFILE_ONE_BYTE ? 1u : 2u;

            expect_element(&view, &cursor, 5u, offset, sizeof(element_data));
            assert(memcmp(view.extension_data + offset, element_data, sizeof(element_data)) == 0);
        }
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);

        /* Writing the same fields gives the same bytes. */
        header.csrcs = vectors[index].csrc_count == 0u ? NULL : csrcs;
        header.csrc_count = vectors[index].csrc_count;
        header.timestamp = view.timestamp;
        header.ssrc = view.ssrc;
        header.sequence_number = view.sequence_number;
        header.payload_type = view.payload_type;
        header.extension_present = 1u;
        header.extension_profile = vectors[index].profile;
        header.extension_elements = &element;
        header.extension_element_count = vectors[index].element_count;
        assert(rtp_packet_write(&header, payload, sizeof(payload), output, sizeof(output),
                                &written) == RTP_STATUS_OK);
        assert(written == datagram_size && memcmp(output, datagram, written) == 0);
    }
}

/* Writes a header with these elements into a view that stays valid until the next call. The
 * extension ends the output, which is no larger than rtp_header_size says. */
static rtp_packet_view write_elements(uint16_t profile, const rtp_extension_element *elements,
                                      size_t count)
{
    static uint8_t datagram[RTP_FIXED_HEADER_SIZE + 8u + 300u];
    const uint32_t csrcs[] = {0x01020304u};
    rtp_header header = {0};
    rtp_packet_view view;
    size_t header_size = 0u;
    size_t written = 0u;

    header.csrcs = csrcs;
    header.csrc_count = 1u;
    header.extension_present = 1u;
    header.extension_profile = profile;
    header.extension_elements = elements;
    header.extension_element_count = count;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size < sizeof(datagram));
    memset(datagram, 0xa5, sizeof(datagram));
    assert(rtp_header_write(&header, datagram, header_size - 1u, &written) ==
           RTP_STATUS_BUFFER_TOO_SMALL);
    assert(written == 0u && datagram[0] == 0xa5u);
    assert(rtp_header_write(&header, datagram, header_size, &written) == RTP_STATUS_OK);
    assert(written == header_size && datagram[written] == 0xa5u);
    assert(rtp_packet_parse(datagram, written, &view) == RTP_STATUS_OK);
    assert(view.extension_profile == profile && view.payload_size == 0u);
    return view;
}

static void test_extension_one_byte(void)
{
    const uint8_t first[] = {0xaau};
    const uint8_t second[16] = {0u, 1u, 2u,  3u,  4u,  5u,  6u,  7u,
                                8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u};
    const uint8_t third[] = {0xb1u, 0xb2u, 0xb3u};
    const rtp_extension_element elements[] = {
        {1u, first, sizeof(first)},
        {RTP_EXTENSION_ONE_BYTE_MAX_ID, second, sizeof(second)},
        {5u, third, sizeof(third)},
    };
    /* Each element header holds the ID and the size minus one, then zeros pad to 24 bytes. */
    const uint8_t expected[24] = {
        0x10u, 0xaau, 0xefu, 0u,  1u,  2u,  3u,  4u,    5u,    6u,    7u,    8u,
        9u,    10u,   11u,   12u, 13u, 14u, 15u, 0x52u, 0xb1u, 0xb2u, 0xb3u, 0u,
    };
    /* ID 1 with 1 to 4 data bytes takes 2 to 5 bytes, one for every remainder. */
    static const uint8_t padded[4][8] = {
        {0x10u, 0u, 0u, 0u},
        {0x11u, 0u, 1u, 0u},
        {0x12u, 0u, 1u, 2u},
        {0x13u, 0u, 1u, 2u, 3u, 0u, 0u, 0u},
    };
    static const size_t padded_size[4] = {4u, 4u, 4u, 8u};
    rtp_packet_view view = write_elements(RTP_EXTENSION_PROFILE_ONE_BYTE, elements, 3u);
    size_t cursor = 0u;

    assert(view.extension_size == sizeof(expected));
    assert(memcmp(view.extension_data, expected, sizeof(expected)) == 0);
    expect_element(&view, &cursor, 1u, 1u, sizeof(first));
    expect_element(&view, &cursor, RTP_EXTENSION_ONE_BYTE_MAX_ID, 3u, sizeof(second));
    expect_element(&view, &cursor, 5u, 20u, sizeof(third));
    expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);

    for (size_t size = 1u; size <= 4u; ++size)
    {
        const rtp_extension_element element = {1u, second, size};

        view = write_elements(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u);
        assert(view.extension_size == padded_size[size - 1u]);
        assert(memcmp(view.extension_data, padded[size - 1u], view.extension_size) == 0);
    }

    /* The hand-written fixture holds ID 1 with two data bytes. */
    assert(rtp_packet_parse(wire_feature_packet, sizeof(wire_feature_packet), &view) ==
           RTP_STATUS_OK);
    cursor = 0u;
    expect_element(&view, &cursor, 1u, 1u, 2u);
    expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
}

static void test_extension_two_byte(void)
{
    static uint8_t largest[RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE];
    const uint8_t small[] = {0xc1u, 0xc2u};
    const rtp_extension_element elements[] = {
        {1u, NULL, 0u},
        {15u, small, sizeof(small)},
        {UINT8_MAX, largest, sizeof(largest)},
    };

    for (size_t index = 0u; index < sizeof(largest); ++index)
    {
        largest[index] = (uint8_t)(index + 1u);
    }

    /* 2 + 0, 2 + 2, and 2 + 255 bytes, padded from 263 to 264. Any appbits are accepted. */
    for (uint16_t profile = RTP_EXTENSION_PROFILE_TWO_BYTE;
         profile <= RTP_EXTENSION_PROFILE_TWO_BYTE + 15u; ++profile)
    {
        const uint8_t expected[] = {1u, 0u, 15u, 2u, 0xc1u, 0xc2u, UINT8_MAX, UINT8_MAX};
        const rtp_packet_view view = write_elements(profile, elements, 3u);
        size_t cursor = 0u;

        assert(view.extension_size == 264u && view.extension_data[263] == 0u);
        assert(memcmp(view.extension_data, expected, sizeof(expected)) == 0);
        assert(memcmp(view.extension_data + 8u, largest, sizeof(largest)) == 0);
        expect_element(&view, &cursor, 1u, 2u, 0u);
        expect_element(&view, &cursor, 15u, 4u, sizeof(small));
        expect_element(&view, &cursor, UINT8_MAX, 8u, sizeof(largest));
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
    }
}

static void test_extension_reading_rules(void)
{
    rtp_packet_view view;
    size_t cursor;

    /* Padding bytes between elements are skipped. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0x00u, 0x00u, 0x21u, 0xbbu, 0xccu, 0x00u};
        view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 1u, 1u, 1u);
        expect_element(&view, &cursor, 2u, 5u, 2u);
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
    }
    /* ID 15 ends the extension, and its length is ignored. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0xffu, 0x20u, 0xbbu, 0x00u, 0x00u, 0x00u};
        view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 1u, 1u, 1u);
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
    }
    /* So does ID 0 with a nonzero length. */
    {
        const uint8_t bytes[] = {0x05u, 0x10u, 0xaau, 0x00u};
        view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE, bytes, sizeof(bytes));
        expect_no_element(&view, 0u, RTP_STATUS_NO_MORE_ELEMENTS);
    }
    /* An element that runs one byte past the extension is malformed, and the earlier ones still
     * read. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0x11u, 0xbbu};
        view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 1u, 1u, 1u);
        expect_no_element(&view, cursor, RTP_STATUS_MALFORMED_PACKET);
    }
    /* In the two-byte form, a zero byte is padding, not an ID. */
    {
        const uint8_t bytes[] = {0x00u, 0x02u, 0x01u, 0xccu};
        view = parse_extension(RTP_EXTENSION_PROFILE_TWO_BYTE, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 2u, 3u, 1u);
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
    }
    {
        const uint8_t bytes[] = {0x00u, 0x00u, 0x00u, 0x07u};
        view = parse_extension(RTP_EXTENSION_PROFILE_TWO_BYTE, bytes, sizeof(bytes));
        expect_no_element(&view, 0u, RTP_STATUS_MALFORMED_PACKET);
    }
    {
        const uint8_t bytes[] = {0x01u, 0x03u, 0xaau, 0xbbu};
        view = parse_extension(RTP_EXTENSION_PROFILE_TWO_BYTE, bytes, sizeof(bytes));
        expect_no_element(&view, 0u, RTP_STATUS_MALFORMED_PACKET);
    }
    /* A zero-length element can take the last two bytes. */
    {
        const uint8_t bytes[] = {0x01u, 0x00u, 0x02u, 0x00u};
        view = parse_extension(RTP_EXTENSION_PROFILE_TWO_BYTE, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 1u, 2u, 0u);
        expect_element(&view, &cursor, 2u, 4u, 0u);
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
    }
    /* Cryptex profiles keep the element layout of their RFC 8285 counterparts. */
    {
        const uint8_t bytes[] = {0x21u, 0x01u, 0x02u, 0x00u};
        view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 2u, 1u, 2u);
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
        view = parse_extension(RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX, bytes, sizeof(bytes));
        cursor = 0u;
        expect_element(&view, &cursor, 0x21u, 2u, 1u);
        expect_no_element(&view, cursor, RTP_STATUS_NO_MORE_ELEMENTS);
    }

    /* No extension, and one without bytes, have no elements. */
    assert(rtp_packet_parse(frame_first_packet, sizeof(frame_first_packet), &view) ==
           RTP_STATUS_OK);
    expect_no_element(&view, 0u, RTP_STATUS_NO_MORE_ELEMENTS);
    view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE, frame_first_packet, 0u);
    expect_no_element(&view, 0u, RTP_STATUS_NO_MORE_ELEMENTS);

    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0x00u, 0x00u};
        const uint16_t unsupported[] = {0x0000u, 0xabcdu, 0x1010u, 0x2000u,
                                        0xbedfu, 0xc1deu, 0xc2dfu};
        rtp_extension_element element;

        for (size_t index = 0u; index < sizeof(unsupported) / sizeof(unsupported[0]); ++index)
        {
            view = parse_extension(unsupported[index], bytes, sizeof(bytes));
            expect_no_element(&view, 0u, RTP_STATUS_UNSUPPORTED_PROFILE);
        }
        view = parse_extension(RTP_EXTENSION_PROFILE_ONE_BYTE, bytes, sizeof(bytes));
        expect_no_element(&view, sizeof(bytes), RTP_STATUS_NO_MORE_ELEMENTS);
        expect_no_element(&view, sizeof(bytes) + 1u, RTP_STATUS_INVALID_ARGUMENT);
        cursor = 0u;
        assert(rtp_packet_view_next_element(NULL, &cursor, &element) ==
               RTP_STATUS_INVALID_ARGUMENT);
        assert(rtp_packet_view_next_element(&view, NULL, &element) == RTP_STATUS_INVALID_ARGUMENT);
        assert(rtp_packet_view_next_element(&view, &cursor, NULL) == RTP_STATUS_INVALID_ARGUMENT);
        assert(cursor == 0u);
    }
}

static void test_extension_write_errors(void)
{
    static const uint8_t data[RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE + 1u] = {0};
    static const struct
    {
        uint16_t profile;
        uint8_t id;
        size_t size;
        rtp_status status;
    } cases[] = {
        /* One-byte elements carry IDs 1-14 and 1-16 bytes. */
        {RTP_EXTENSION_PROFILE_ONE_BYTE, 0u, 1u, RTP_STATUS_FIELD_OUT_OF_RANGE},
        {RTP_EXTENSION_PROFILE_ONE_BYTE, 15u, 1u, RTP_STATUS_FIELD_OUT_OF_RANGE},
        {RTP_EXTENSION_PROFILE_ONE_BYTE, 1u, 0u, RTP_STATUS_FIELD_OUT_OF_RANGE},
        {RTP_EXTENSION_PROFILE_ONE_BYTE, 1u, 17u, RTP_STATUS_FIELD_OUT_OF_RANGE},
        /* Two-byte elements carry IDs 1-255 and 0-255 bytes. */
        {RTP_EXTENSION_PROFILE_TWO_BYTE, 0u, 1u, RTP_STATUS_FIELD_OUT_OF_RANGE},
        {RTP_EXTENSION_PROFILE_TWO_BYTE, 1u, 256u, RTP_STATUS_FIELD_OUT_OF_RANGE},
        /* Cryptex profiles are the SRTP layer's to produce. */
        {RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX, 1u, 1u, RTP_STATUS_UNSUPPORTED_PROFILE},
        {RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX, 1u, 1u, RTP_STATUS_UNSUPPORTED_PROFILE},
        {0x1234u, 1u, 1u, RTP_STATUS_UNSUPPORTED_PROFILE},
        {0u, 1u, 1u, RTP_STATUS_UNSUPPORTED_PROFILE},
    };
    /* Enough two-byte elements of no data to fill 65,535 words, and one more. */
    static rtp_extension_element many[(size_t)UINT16_MAX * 4u / 2u + 1u];
    /* The first element is always valid, so a writer that checked while writing would show. */
    rtp_extension_element elements[2] = {{1u, data, 1u}, {2u, data, 1u}};
    rtp_header header = {0};
    size_t header_size = 123u;

    header.extension_present = 1u;
    header.extension_elements = elements;
    header.extension_element_count = 2u;
    for (size_t index = 0u; index < sizeof(cases) / sizeof(cases[0]); ++index)
    {
        header.extension_profile = cases[index].profile;
        elements[1].id = cases[index].id;
        elements[1].size = cases[index].size;
        expect_write_fails(&header, 64u, cases[index].status);
        assert(rtp_header_size(&header, &header_size) == cases[index].status);
        assert(header_size == 123u);
    }

    header.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
    elements[1] = (rtp_extension_element){2u, NULL, 1u};
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    elements[1].data = data;
    header.extension_elements = NULL;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    header.extension_elements = elements;
    /* Elements and encoded bytes contradict each other, and both need the flag. */
    header.extension_data = data;
    header.extension_size = 4u;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    header.extension_size = 0u;
    header.extension_profile = 0u;
    header.extension_present = 0u;
    expect_write_fails(&header, 64u, RTP_STATUS_INVALID_ARGUMENT);
    assert(header_size == 123u);

    /* The extension length field counts 32-bit words in 16 bits: 1,020 elements of 257 bytes
     * fill 65,535 words exactly, and one more does not fit. */
    for (size_t index = 0u; index < sizeof(many) / sizeof(many[0]); ++index)
    {
        many[index] = (rtp_extension_element){1u, NULL, RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE};
    }
    header.extension_present = 1u;
    header.extension_profile = RTP_EXTENSION_PROFILE_TWO_BYTE;
    header.extension_elements = many;
    header.extension_element_count = 1020u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 16u + (size_t)UINT16_MAX * 4u);
    header_size = 123u;
    header.extension_element_count = 1021u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
    assert(header_size == 123u);

    /* 131,070 elements of two bytes fill 65,535 words exactly; 131,071 are too many. */
    for (size_t index = 0u; index < sizeof(many) / sizeof(many[0]); ++index)
    {
        many[index] = (rtp_extension_element){1u, NULL, 0u};
    }
    header.extension_element_count = sizeof(many) / sizeof(many[0]) - 1u;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_OK);
    assert(header_size == 16u + (size_t)UINT16_MAX * 4u);
    header_size = 123u;
    ++header.extension_element_count;
    assert(rtp_header_size(&header, &header_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
    assert(header_size == 123u);
}

int main(void)
{
    test_wire_feature_fixture();
    test_maximum_extension_size();
    test_frame_packets();
    test_csrc_counts();
    test_extension_padding_and_empty_payload();
    test_malformed_packets();
    test_reserved_payload_types();
    test_header_size();
    test_write_errors();
    test_write_rejects_overlapping_fields();
    test_write_moves_payload();
    test_parse_arguments();
    test_rfc9335_vectors();
    test_extension_one_byte();
    test_extension_two_byte();
    test_extension_reading_rules();
    test_extension_write_errors();
    return 0;
}
