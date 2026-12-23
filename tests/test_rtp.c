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
    rtp_packet packet = {0};
    rtp_packet_view view;
    uint8_t output[sizeof(wire_feature_packet)];
    uint32_t csrc = 0u;
    size_t packet_size = 0u;
    size_t written = 0u;

    packet.csrcs = csrcs;
    packet.extension_data = extension;
    packet.payload = payload;
    packet.csrc_count = 1u;
    packet.extension_size = sizeof(extension);
    packet.payload_size = sizeof(payload);
    packet.timestamp = 0x01020304u;
    packet.ssrc = 0xa0b0c0d0u;
    packet.sequence_number = 0x1234u;
    packet.extension_profile = 0xBEDEu;
    packet.payload_type = 126u;
    packet.marker = 1u;
    packet.extension_present = 1u;
    packet.padding_size = 3u;

    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_OK);
    assert(packet_size == sizeof(wire_feature_packet));
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == sizeof(wire_feature_packet));
    assert(memcmp(output, wire_feature_packet, sizeof(output)) == 0);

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
    rtp_packet_view view;

    input[0] = 0x90u;
    input[14u] = 0xffu;
    input[15u] = 0xffu;
    assert(rtp_packet_parse(input, sizeof(input), &view) == RTP_STATUS_OK);
    assert(view.extension_size == (size_t)UINT16_MAX * 4u);
    assert(view.payload_size == 0u && view.payload == input + sizeof(input));
}

/* Writes the fields of a parsed packet and checks that the original bytes come back. */
static void expect_rewrite(const rtp_packet_view *view, const uint8_t *bytes, size_t size)
{
    rtp_packet packet = {0};
    uint8_t output[64];
    size_t written = 0u;

    assert(view->csrc_count == 0u && view->extension_present == 0u);
    packet.payload = view->payload;
    packet.payload_size = view->payload_size;
    packet.timestamp = view->timestamp;
    packet.ssrc = view->ssrc;
    packet.sequence_number = view->sequence_number;
    packet.payload_type = view->payload_type;
    packet.marker = view->marker;
    packet.padding_size = view->padding_size;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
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
        rtp_packet packet = {0};
        rtp_packet_view view;
        size_t written = 0u;

        packet.csrcs = count == 0u ? NULL : csrcs;
        packet.payload = payload;
        packet.csrc_count = (uint8_t)count;
        packet.payload_size = sizeof(payload);
        assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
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

    {
        rtp_packet packet = {0};
        size_t packet_size = 123u;
        packet.csrc_count = RTP_MAX_CSRC_COUNT + 1u;
        assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_LIMIT_EXCEEDED);
        assert(packet_size == 123u);
    }
}

static void test_extension_padding_and_empty_payload(void)
{
    /* RFC 8285 two-byte form: ID 1 with two data bytes, ID 2 with none, then two padding
     * bytes. */
    const uint8_t extension[] = {0x01u, 0x02u, 0xaau, 0xbbu, 0x02u, 0x00u, 0x00u, 0x00u};
    const uint8_t payload[] = {9u, 10u, 11u};
    rtp_packet packet = {0};
    rtp_packet_view view;
    uint8_t output[64];
    size_t packet_size = 0u;
    size_t written = 0u;

    packet.extension_data = extension;
    packet.payload = payload;
    packet.extension_size = sizeof(extension);
    packet.payload_size = sizeof(payload);
    packet.extension_profile = 0x1000u;
    packet.extension_present = 1u;
    packet.padding_size = 4u;
    packet.payload_type = RTP_MAX_PAYLOAD_TYPE;
    packet.marker = 1u;
    packet.sequence_number = UINT16_MAX;
    packet.timestamp = UINT32_MAX;
    packet.ssrc = 0x10203040u;

    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_OK);
    assert(packet_size == 31u);
    memset(output, 0xa5, sizeof(output));
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == packet_size);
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

    packet.extension_data = NULL;
    packet.extension_size = 0u;
    packet.payload = NULL;
    packet.payload_size = 0u;
    packet.padding_size = 0u;
    packet.extension_profile = 0xBEDEu;
    packet.sequence_number = 0u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == 16u);
    assert(rtp_packet_parse(output, written, &view) == RTP_STATUS_OK);
    assert(view.extension_present == 1u);
    assert(view.extension_size == 0u && view.extension_data == output + 16u);
    assert(view.payload_size == 0u && view.payload == output + 16u);
    assert(view.padding_size == 0u);
    assert(view.sequence_number == 0u);

    packet.extension_present = 0u;
    packet.extension_size = 4u;
    packet.extension_data = extension;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_INVALID_ARGUMENT);
    packet.extension_present = 1u;
    packet.extension_size = 2u;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_INVALID_ARGUMENT);
}

static void test_malformed_packets(void)
{
    uint8_t input[32] = {0};
    rtp_packet_view sentinel;
    rtp_packet_view before;

    memset(&sentinel, 0xa5, sizeof(sentinel));
    before = sentinel;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE - 1u, &sentinel) ==
           RTP_STATUS_TRUNCATED_INPUT);
    assert(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    memset(input, 0, sizeof(input));
    input[0] = 0x82u;
    for (size_t size = RTP_FIXED_HEADER_SIZE; size < RTP_FIXED_HEADER_SIZE + 8u; ++size)
    {
        assert(rtp_packet_parse(input, size, &sentinel) == RTP_STATUS_TRUNCATED_INPUT);
    }

    /* The datagram ends inside the four-byte extension header. */
    memset(input, 0, sizeof(input));
    input[0] = 0x90u;
    for (size_t size = RTP_FIXED_HEADER_SIZE; size < RTP_FIXED_HEADER_SIZE + 4u; ++size)
    {
        assert(rtp_packet_parse(input, size, &sentinel) == RTP_STATUS_TRUNCATED_INPUT);
        assert(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    }

    input[14u] = 0xffu;
    input[15u] = 0xffu;
    assert(rtp_packet_parse(input, 16u, &sentinel) == RTP_STATUS_TRUNCATED_INPUT);
    /* One word of extension, but only three of its bytes. */
    input[14u] = 0u;
    input[15u] = 1u;
    assert(rtp_packet_parse(input, 19u, &sentinel) == RTP_STATUS_TRUNCATED_INPUT);
    assert(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    assert(rtp_packet_parse(input, 20u, &sentinel) == RTP_STATUS_OK);

    memset(input, 0, sizeof(input));
    input[0] = 0xa0u;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE, &sentinel) == RTP_STATUS_TRUNCATED_INPUT);
    input[12u] = 0u;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE + 1u, &sentinel) ==
           RTP_STATUS_MALFORMED_PACKET);
    input[12u] = 2u;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE + 1u, &sentinel) ==
           RTP_STATUS_MALFORMED_PACKET);
    input[13u] = 2u;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE + 2u, &sentinel) == RTP_STATUS_OK);

    /* Padding counts only bytes after the extension, and may cover all of them. RFC 3550
     * Appendix A.1 suggests a smaller count, but Section 5.1 does not require a payload. */
    memset(input, 0, sizeof(input));
    input[0] = 0xb0u;
    input[15u] = 1u;
    input[23u] = 5u;
    assert(rtp_packet_parse(input, 24u, &sentinel) == RTP_STATUS_MALFORMED_PACKET);
    input[23u] = 4u;
    assert(rtp_packet_parse(input, 24u, &sentinel) == RTP_STATUS_OK);
    assert(sentinel.extension_size == 4u && sentinel.payload_size == 0u);
    assert(sentinel.payload == input + 20u);
    assert(sentinel.padding_size == 4u);

    {
        const uint8_t versions[] = {0u, 1u, 3u};
        for (size_t index = 0u; index < sizeof(versions); ++index)
        {
            input[0] = (uint8_t)(versions[index] << 6u);
            assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE, &sentinel) ==
                   RTP_STATUS_UNSUPPORTED_VERSION);
        }
    }

    memset(&sentinel, 0xa5, sizeof(sentinel));
    before = sentinel;
    input[0] = 0x40u;
    assert(rtp_packet_parse(input, RTP_FIXED_HEADER_SIZE, &sentinel) ==
           RTP_STATUS_UNSUPPORTED_VERSION);
    assert(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    {
        const uint8_t csrc_bytes[4] = {1u, 2u, 3u, 4u};
        rtp_packet_view view = {0};
        uint32_t csrc = 0xdeadbeefu;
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
    rtp_packet packet = {0};
    rtp_packet_view sentinel;
    rtp_packet_view before;
    uint8_t input[28] = {0x80u};
    uint8_t output[32];
    uint8_t output_before[sizeof(output)];
    size_t packet_size = 123u;
    size_t written = 0xfeedfaceu;

    memset(&sentinel, 0xa5, sizeof(sentinel));
    before = sentinel;
    memset(output, 0xa5, sizeof(output));
    memcpy(output_before, output, sizeof(output));

    for (uint8_t payload_type = RTP_FIRST_RESERVED_PAYLOAD_TYPE;
         payload_type <= RTP_LAST_RESERVED_PAYLOAD_TYPE; ++payload_type)
    {
        for (uint8_t marker = 0u; marker <= 1u; ++marker)
        {
            packet.payload_type = payload_type;
            packet.marker = marker;
            assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
            assert(packet_size == 123u);
            assert(rtp_packet_write(&packet, output, sizeof(output), &written) ==
                   RTP_STATUS_FIELD_OUT_OF_RANGE);
            assert(memcmp(output, output_before, sizeof(output)) == 0);
            assert(written == 0xfeedfaceu);

            input[1] = (uint8_t)((marker != 0u ? 0x80u : 0u) | payload_type);
            assert(rtp_packet_parse(input, sizeof(input), &sentinel) ==
                   RTP_STATUS_FIELD_OUT_OF_RANGE);
            assert(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
        }
    }

    /* The start of an RTCP sender report (RFC 3550 Section 6.4.1): V=2, RC=0, PT=200, length 6. */
    {
        const uint8_t sender_report[28] = {0x80u, 200u, 0x00u, 0x06u};
        assert(rtp_packet_parse(sender_report, sizeof(sender_report), &sentinel) ==
               RTP_STATUS_FIELD_OUT_OF_RANGE);
        assert(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    }

    /* The neighbours of the reserved range are ordinary payload types. */
    packet.marker = 1u;
    packet.payload_type = RTP_FIRST_RESERVED_PAYLOAD_TYPE - 1u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(rtp_packet_parse(output, written, &sentinel) == RTP_STATUS_OK);
    assert(sentinel.payload_type == RTP_FIRST_RESERVED_PAYLOAD_TYPE - 1u);
    packet.payload_type = RTP_LAST_RESERVED_PAYLOAD_TYPE + 1u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(rtp_packet_parse(output, written, &sentinel) == RTP_STATUS_OK);
    assert(sentinel.payload_type == RTP_LAST_RESERVED_PAYLOAD_TYPE + 1u);
}

static void test_header_size(void)
{
    const uint32_t csrcs[] = {0x01020304u, 0x05060708u};
    const uint8_t extension[] = {0x10u, 0xaau, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    const uint8_t payload[] = {1u, 2u, 3u};
    rtp_packet packet = {0};
    size_t header_size = 0u;

    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
    assert(header_size == RTP_FIXED_HEADER_SIZE);

    packet.extension_present = 1u;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
    assert(header_size == RTP_FIXED_HEADER_SIZE + 4u);

    /* Payload, padding, and payload type do not change the header, and are not checked. */
    packet.csrcs = csrcs;
    packet.csrc_count = 2u;
    packet.extension_data = extension;
    packet.extension_size = sizeof(extension);
    packet.extension_profile = 0xBEDEu;
    packet.payload_size = 1000u;
    packet.padding_size = 7u;
    packet.payload_type = RTP_FIRST_RESERVED_PAYLOAD_TYPE;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
    assert(header_size == RTP_FIXED_HEADER_SIZE + 8u + 4u + sizeof(extension));

    header_size = 123u;
    assert(rtp_packet_header_size(NULL, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_header_size(&packet, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    packet.csrc_count = RTP_MAX_CSRC_COUNT + 1u;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_LIMIT_EXCEEDED);
    packet.csrc_count = 2u;
    packet.csrcs = NULL;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    packet.csrcs = csrcs;
    packet.extension_size = 6u;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    packet.extension_size = (size_t)UINT16_MAX * 4u;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
    assert(header_size == RTP_FIXED_HEADER_SIZE + 8u + 4u + (size_t)UINT16_MAX * 4u);
    header_size = 123u;
    packet.extension_size = ((size_t)UINT16_MAX + 1u) * 4u;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_LIMIT_EXCEEDED);
    packet.extension_present = 0u;
    packet.extension_size = 4u;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    packet.extension_present = 1u;
    packet.extension_size = sizeof(extension);
    packet.extension_data = NULL;
    assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_INVALID_ARGUMENT);
    assert(header_size == 123u);

    /* The header size is where a payload built in place has to start. */
    {
        const uint8_t expected[] = {
            0x92u, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
            0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x08u, 0xbeu, 0xdeu, 0x00u, 0x02u,
            0x10u, 0xaau, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x02u, 0x03u,
        };
        uint8_t output[64];
        size_t written = 0u;

        packet.extension_data = extension;
        packet.payload_size = sizeof(payload);
        packet.padding_size = 0u;
        packet.payload_type = 96u;
        assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
        assert(header_size == sizeof(expected) - sizeof(payload));
        memset(output, 0xa5, sizeof(output));
        memcpy(output + header_size, payload, sizeof(payload));
        packet.payload = output + header_size;
        assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
        assert(written == sizeof(expected) && memcmp(output, expected, written) == 0);
    }
}

static void test_write_failures_leave_outputs_unchanged(void)
{
    const uint8_t extension[] = {1u, 2u, 3u, 4u};
    const uint8_t payload[] = {5u, 6u, 7u, 8u};
    rtp_packet packet = {0};
    uint8_t output[32];
    uint8_t before[sizeof(output)];
    size_t written = 0xfeedfaceu;

    packet.extension_data = extension;
    packet.extension_size = sizeof(extension);
    packet.extension_present = 1u;
    packet.payload = payload;
    packet.payload_size = sizeof(payload);

    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    packet.extension_size = 2u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(memcmp(output, before, sizeof(output)) == 0);
    assert(written == 0xfeedfaceu);

    packet.extension_size = sizeof(extension);
    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    assert(rtp_packet_write(&packet, output, 12u, &written) == RTP_STATUS_BUFFER_TOO_SMALL);
    assert(memcmp(output, before, sizeof(output)) == 0);
    assert(written == 0xfeedfaceu);

    packet.csrc_count = 1u;
    packet.csrcs = NULL;
    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(memcmp(output, before, sizeof(output)) == 0);
    assert(written == 0xfeedfaceu);
}

static void test_write_rejects_overlapping_input(void)
{
    rtp_packet packet = {0};
    uint8_t output[32];
    uint8_t before[sizeof(output)];
    size_t written = 0xfeedfaceu;

    packet.payload = output + 1u;
    packet.payload_size = 4u;
    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(memcmp(output, before, sizeof(output)) == 0);
    assert(written == 0xfeedfaceu);

    /* A payload in the part of the buffer the packet does not reach is an ordinary input, even
     * right behind the packet's last byte. */
    packet.payload = output + RTP_FIXED_HEADER_SIZE + 4u;
    packet.payload_size = 4u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == RTP_FIXED_HEADER_SIZE + 4u);
    assert(memcmp(output + RTP_FIXED_HEADER_SIZE, before + RTP_FIXED_HEADER_SIZE + 4u, 4u) == 0);

    /* An empty payload overlaps nothing, wherever it points. */
    packet.payload = output + 2u;
    packet.payload_size = 0u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == RTP_FIXED_HEADER_SIZE);

    /* So are CSRCs that end right where the output starts. */
    {
        uint32_t storage[8] = {0x01020304u};
        uint8_t *buffer = (uint8_t *)storage;

        packet.payload = NULL;
        packet.csrc_count = 1u;
        packet.csrcs = storage;
        assert(rtp_packet_write(&packet, buffer + 4u, RTP_FIXED_HEADER_SIZE + 4u, &written) ==
               RTP_STATUS_OK);
        assert(written == RTP_FIXED_HEADER_SIZE + 4u);
        assert(buffer[16] == 1u && buffer[19] == 4u);
        packet.csrc_count = 0u;
        packet.csrcs = NULL;
    }

    /* CSRCs and extension data are never used in place, even where the packet puts them. */
    {
        const uint8_t payload[] = {1u, 2u, 3u, 4u};
        uint32_t storage[8];
        uint8_t *buffer = (uint8_t *)storage;

        packet.payload = payload;
        packet.csrc_count = 1u;
        packet.csrcs = storage + 3u;
        memset(storage, 0xa5, sizeof(storage));
        memcpy(before, buffer, sizeof(storage));
        written = 0xfeedfaceu;
        assert(rtp_packet_write(&packet, buffer, sizeof(storage), &written) ==
               RTP_STATUS_INVALID_ARGUMENT);
        assert(memcmp(buffer, before, sizeof(storage)) == 0);
        assert(written == 0xfeedfaceu);

        packet.csrc_count = 0u;
        packet.csrcs = NULL;
        packet.extension_present = 1u;
        packet.extension_data = output + RTP_FIXED_HEADER_SIZE + 4u;
        packet.extension_size = 4u;
        memset(output, 0xa5, sizeof(output));
        memcpy(before, output, sizeof(output));
        assert(rtp_packet_write(&packet, output, sizeof(output), &written) ==
               RTP_STATUS_INVALID_ARGUMENT);
        assert(memcmp(output, before, sizeof(output)) == 0);
        assert(written == 0xfeedfaceu);
    }
}

static void test_write_uses_payload_in_place(void)
{
    const uint32_t csrcs[] = {0x01020304u};
    const uint8_t payload[] = {1u, 2u, 3u, 4u, 5u};
    const uint8_t expected[] = {
        0xa1u, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x01u, 0x02u, 0x03u, 0x04u, 0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x00u, 0x00u, 0x03u,
    };
    rtp_packet packet = {0};
    uint8_t output[64];
    size_t written = 0u;

    packet.csrcs = csrcs;
    packet.csrc_count = 1u;
    packet.payload_size = sizeof(payload);
    packet.padding_size = 3u;
    packet.payload_type = 96u;
    memset(output, 0xa5, sizeof(output));
    memcpy(output + RTP_FIXED_HEADER_SIZE + 4u, payload, sizeof(payload));
    packet.payload = output + RTP_FIXED_HEADER_SIZE + 4u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == sizeof(expected) && memcmp(output, expected, written) == 0);

    /* A one-byte payload in place. */
    packet.payload_size = 1u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
    assert(written == RTP_FIXED_HEADER_SIZE + 4u + 1u + 3u && output[16] == 1u && output[19] == 3u);

    /* One byte off the in-place position still overlaps and is rejected. */
    packet.payload = output + RTP_FIXED_HEADER_SIZE + 3u;
    assert(rtp_packet_write(&packet, output, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
}

static void test_argument_and_limit_errors(void)
{
    const uint8_t extension[4] = {0};
    const uint8_t payload[] = {1u};
    uint8_t input[RTP_FIXED_HEADER_SIZE] = {0x80u};
    uint8_t output[32];
    uint8_t before[sizeof(output)];
    rtp_packet packet = {0};
    rtp_packet_view view;
    size_t packet_size = 0u;
    size_t written = 0xfeedfaceu;
    uint32_t csrc = 0u;

    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));
    assert(rtp_packet_parse(NULL, sizeof(input), &view) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_parse(input, sizeof(input), NULL) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_view_csrc(NULL, 0u, &csrc) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_size(NULL, &packet_size) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_size(&packet, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_write(&packet, NULL, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_write(&packet, output, sizeof(output), NULL) == RTP_STATUS_INVALID_ARGUMENT);

    /* A null pointer is reported before the fields are checked. */
    packet.payload_type = RTP_FIRST_RESERVED_PAYLOAD_TYPE;
    assert(rtp_packet_write(&packet, NULL, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_write(&packet, output, sizeof(output), NULL) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_packet_size(&packet, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    packet.csrc_count = RTP_MAX_CSRC_COUNT + 1u;
    assert(rtp_packet_header_size(&packet, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    packet.csrc_count = 0u;
    assert(written == 0xfeedfaceu);
    assert(memcmp(output, before, sizeof(output)) == 0);

    packet.payload_type = RTP_MAX_PAYLOAD_TYPE + 1u;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_FIELD_OUT_OF_RANGE);
    packet.payload_type = 0u;

    /* A size is given but its buffer is missing. */
    packet.payload_size = sizeof(payload);
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_INVALID_ARGUMENT);
    packet.payload = payload;
    packet.extension_present = 1u;
    packet.extension_size = sizeof(extension);
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_INVALID_ARGUMENT);
    packet.extension_data = extension;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_OK);

    /* The extension length field counts 32-bit words in 16 bits. */
    packet.extension_size = ((size_t)UINT16_MAX + 1u) * 4u;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_LIMIT_EXCEEDED);
    packet.extension_present = 0u;
    packet.extension_size = 0u;

    /* The packet size fits in size_t exactly, and then by one byte too many. */
    packet.payload_size = SIZE_MAX - RTP_FIXED_HEADER_SIZE;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_OK);
    assert(packet_size == SIZE_MAX);
    packet_size = 123u;
    packet.payload_size = SIZE_MAX - RTP_FIXED_HEADER_SIZE + 1u;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_LIMIT_EXCEEDED);
    packet.payload_size = SIZE_MAX - RTP_FIXED_HEADER_SIZE;
    packet.padding_size = 1u;
    assert(rtp_packet_size(&packet, &packet_size) == RTP_STATUS_LIMIT_EXCEEDED);
    assert(packet_size == 123u);
}

/* For a zero-size element, data is where the element's data would start in the extension. */
static void expect_element(rtp_extension_iterator *iterator, uint8_t id, const uint8_t *data,
                           size_t size)
{
    rtp_extension_element element = {0};

    assert(rtp_extension_iterator_next(iterator, &element) == RTP_STATUS_OK);
    assert(element.id == id);
    assert(element.size == size);
    assert(size == 0u ? element.data == data : memcmp(element.data, data, size) == 0);
}

static void expect_end(rtp_extension_iterator *iterator)
{
    rtp_extension_element element;
    rtp_extension_element before;

    memset(&element, 0xa5, sizeof(element));
    before = element;
    assert(rtp_extension_iterator_next(iterator, &element) == RTP_STATUS_NO_MORE_ELEMENTS);
    assert(rtp_extension_iterator_next(iterator, &element) == RTP_STATUS_NO_MORE_ELEMENTS);
    assert(memcmp(&element, &before, sizeof(element)) == 0);
}

static void expect_malformed(rtp_extension_iterator *iterator)
{
    rtp_extension_iterator iterator_before = *iterator;
    rtp_extension_element element;
    rtp_extension_element before;

    memset(&element, 0xa5, sizeof(element));
    before = element;
    assert(rtp_extension_iterator_next(iterator, &element) == RTP_STATUS_MALFORMED_PACKET);
    assert(memcmp(&element, &before, sizeof(element)) == 0);
    assert(memcmp(iterator, &iterator_before, sizeof(*iterator)) == 0);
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
    const rtp_extension_element element = {element_data, sizeof(element_data), 5u};
    uint8_t payload[16];

    memset(payload, 0xab, sizeof(payload));
    for (size_t index = 0u; index < sizeof(vectors) / sizeof(vectors[0]); ++index)
    {
        uint8_t datagram[64];
        uint8_t output[64];
        uint8_t extension[8];
        const size_t datagram_size = vectors[index].header_size + sizeof(payload);
        rtp_packet_view view;
        rtp_packet packet = {0};
        rtp_extension_iterator iterator;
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
        assert(rtp_extension_iterator_init(&iterator, view.extension_profile, view.extension_data,
                                           view.extension_size) == RTP_STATUS_OK);
        if (vectors[index].element_count != 0u)
        {
            expect_element(&iterator, element.id, element.data, element.size);
        }
        expect_end(&iterator);

        /* Writing the same fields gives the same bytes. */
        packet.csrcs = vectors[index].csrc_count == 0u ? NULL : csrcs;
        packet.csrc_count = vectors[index].csrc_count;
        packet.payload = payload;
        packet.payload_size = sizeof(payload);
        packet.timestamp = view.timestamp;
        packet.ssrc = view.ssrc;
        packet.sequence_number = view.sequence_number;
        packet.payload_type = view.payload_type;
        packet.extension_present = 1u;
        packet.extension_profile = vectors[index].profile;
        assert(rtp_extension_write(vectors[index].profile, &element, vectors[index].element_count,
                                   extension, sizeof(extension),
                                   &packet.extension_size) == RTP_STATUS_OK);
        packet.extension_data = packet.extension_size == 0u ? NULL : extension;
        assert(rtp_packet_write(&packet, output, sizeof(output), &written) == RTP_STATUS_OK);
        assert(written == datagram_size && memcmp(output, datagram, written) == 0);
    }
}

static void test_extension_one_byte(void)
{
    const uint8_t first[] = {0xaau};
    const uint8_t second[16] = {0u, 1u, 2u,  3u,  4u,  5u,  6u,  7u,
                                8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u};
    const uint8_t third[] = {0xb1u, 0xb2u, 0xb3u};
    const rtp_extension_element elements[] = {
        {first, sizeof(first), 1u},
        {second, sizeof(second), RTP_EXTENSION_ONE_BYTE_MAX_ID},
        {third, sizeof(third), 5u},
    };
    /* Each element header holds the ID and the size minus one, then zeros pad to 24 bytes. */
    const uint8_t expected[24] = {
        0x10u, 0xaau, 0xefu, 0u,  1u,  2u,  3u,  4u,    5u,    6u,    7u,    8u,
        9u,    10u,   11u,   12u, 13u, 14u, 15u, 0x52u, 0xb1u, 0xb2u, 0xb3u, 0u,
    };
    const uint32_t csrcs[] = {0x01020304u};
    uint8_t extension[32];
    uint8_t datagram[64];
    rtp_packet packet = {0};
    rtp_packet_view view;
    rtp_extension_iterator iterator;
    size_t extension_size = 0u;
    size_t written = 0u;

    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_ONE_BYTE, elements, 3u, &extension_size) ==
           RTP_STATUS_OK);
    assert(extension_size == sizeof(expected));
    memset(extension, 0xa5, sizeof(extension));
    assert(rtp_extension_write(RTP_EXTENSION_PROFILE_ONE_BYTE, elements, 3u, extension,
                               sizeof(extension), &written) == RTP_STATUS_OK);
    assert(written == sizeof(expected));
    assert(memcmp(extension, expected, sizeof(expected)) == 0);
    assert(extension[sizeof(expected)] == 0xa5u);

    /* Through a whole packet and back. */
    packet.csrcs = csrcs;
    packet.csrc_count = 1u;
    packet.extension_present = 1u;
    packet.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
    packet.extension_data = extension;
    packet.extension_size = written;
    packet.payload_type = 96u;
    assert(rtp_packet_write(&packet, datagram, sizeof(datagram), &written) == RTP_STATUS_OK);
    assert(rtp_packet_parse(datagram, written, &view) == RTP_STATUS_OK);
    assert(rtp_extension_iterator_init(&iterator, view.extension_profile, view.extension_data,
                                       view.extension_size) == RTP_STATUS_OK);
    expect_element(&iterator, 1u, first, sizeof(first));
    expect_element(&iterator, RTP_EXTENSION_ONE_BYTE_MAX_ID, second, sizeof(second));
    expect_element(&iterator, 5u, third, sizeof(third));
    expect_end(&iterator);

    /* Padding for every remainder: ID 1 with 1 to 4 data bytes takes 2 to 5 bytes. An output of
     * exactly the padded size is enough. */
    {
        static const uint8_t padded[4][8] = {
            {0x10u, 0u, 0u, 0u},
            {0x11u, 0u, 1u, 0u},
            {0x12u, 0u, 1u, 2u},
            {0x13u, 0u, 1u, 2u, 3u, 0u, 0u, 0u},
        };
        static const size_t padded_size[4] = {4u, 4u, 4u, 8u};

        for (size_t size = 1u; size <= 4u; ++size)
        {
            const rtp_extension_element element = {second, size, 1u};
            uint8_t exact[8];

            assert(rtp_extension_size(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u,
                                      &extension_size) == RTP_STATUS_OK);
            assert(extension_size == padded_size[size - 1u]);
            memset(exact, 0xa5, sizeof(exact));
            assert(rtp_extension_write(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, exact,
                                       extension_size, &written) == RTP_STATUS_OK);
            assert(written == extension_size);
            assert(memcmp(exact, padded[size - 1u], written) == 0);
        }
    }

    /* The hand-written fixture holds ID 1 with two data bytes. */
    assert(rtp_packet_parse(wire_feature_packet, sizeof(wire_feature_packet), &view) ==
           RTP_STATUS_OK);
    assert(rtp_extension_iterator_init(&iterator, view.extension_profile, view.extension_data,
                                       view.extension_size) == RTP_STATUS_OK);
    expect_element(&iterator, 1u, wire_feature_packet + 21u, 2u);
    expect_end(&iterator);
}

static void test_extension_two_byte(void)
{
    static uint8_t largest[RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE];
    const uint8_t small[] = {0xc1u, 0xc2u};
    rtp_extension_element elements[3] = {
        {NULL, 0u, 1u},
        {small, sizeof(small), 15u},
        {largest, sizeof(largest), UINT8_MAX},
    };
    static uint8_t extension[300];
    rtp_extension_iterator iterator;
    size_t extension_size = 0u;
    size_t written = 0u;

    for (size_t index = 0u; index < sizeof(largest); ++index)
    {
        largest[index] = (uint8_t)(index + 1u);
    }

    /* 2 + 0, 2 + 2, and 2 + 255 bytes, padded from 263 to 264. Any appbits are accepted. */
    for (uint16_t profile = RTP_EXTENSION_PROFILE_TWO_BYTE;
         profile <= RTP_EXTENSION_PROFILE_TWO_BYTE + 15u; ++profile)
    {
        assert(rtp_extension_size(profile, elements, 3u, &extension_size) == RTP_STATUS_OK);
        assert(extension_size == 264u);
        memset(extension, 0xa5, sizeof(extension));
        assert(rtp_extension_write(profile, elements, 3u, extension, sizeof(extension), &written) ==
               RTP_STATUS_OK);
        assert(written == 264u);
        assert(extension[0] == 1u && extension[1] == 0u);
        assert(extension[2] == 15u && extension[3] == 2u);
        assert(extension[4] == 0xc1u && extension[5] == 0xc2u);
        assert(extension[6] == UINT8_MAX && extension[7] == UINT8_MAX);
        assert(memcmp(extension + 8u, largest, sizeof(largest)) == 0);
        assert(extension[263] == 0u && extension[264] == 0xa5u);

        assert(rtp_extension_iterator_init(&iterator, profile, extension, written) ==
               RTP_STATUS_OK);
        expect_element(&iterator, 1u, extension + 2u, 0u);
        expect_element(&iterator, 15u, small, sizeof(small));
        expect_element(&iterator, UINT8_MAX, largest, sizeof(largest));
        expect_end(&iterator);
    }

    /* No elements is an empty extension. */
    written = 123u;
    assert(rtp_extension_write(RTP_EXTENSION_PROFILE_TWO_BYTE, NULL, 0u, extension,
                               sizeof(extension), &written) == RTP_STATUS_OK);
    assert(written == 0u);
}

static void test_extension_iterator_rules(void)
{
    rtp_extension_iterator iterator;
    rtp_extension_iterator before;
    rtp_extension_element element = {0};

    /* Padding bytes between elements are skipped. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0x00u, 0x00u, 0x21u, 0xbbu, 0xccu, 0x00u};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 1u, bytes + 1u, 1u);
        expect_element(&iterator, 2u, bytes + 5u, 2u);
        expect_end(&iterator);
    }
    /* ID 15 ends the extension, and its length is ignored. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0xffu, 0x20u, 0xbbu, 0x00u, 0x00u, 0x00u};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 1u, bytes + 1u, 1u);
        expect_end(&iterator);
    }
    /* So does ID 0 with a nonzero length. */
    {
        const uint8_t bytes[] = {0x05u, 0x10u, 0xaau, 0x00u};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_end(&iterator);
    }
    /* An element that runs past the extension is malformed, and the earlier ones still read. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0x13u, 0xbbu};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 1u, bytes + 1u, 1u);
        expect_malformed(&iterator);
        expect_malformed(&iterator);
    }
    /* In the two-byte form, a zero byte is padding, not an ID. */
    {
        const uint8_t bytes[] = {0x00u, 0x02u, 0x01u, 0xccu};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_TWO_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 2u, bytes + 3u, 1u);
        expect_end(&iterator);
    }
    {
        const uint8_t bytes[] = {0x00u, 0x00u, 0x00u, 0x07u};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_TWO_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_malformed(&iterator);
    }
    {
        const uint8_t bytes[] = {0x01u, 0x05u, 0xaau, 0xbbu};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_TWO_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_malformed(&iterator);
    }
    /* A zero-length element can take the last two bytes. */
    {
        const uint8_t bytes[] = {0x01u, 0x00u, 0x02u, 0x00u};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_TWO_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 1u, bytes + 2u, 0u);
        expect_element(&iterator, 2u, bytes + 4u, 0u);
        expect_end(&iterator);
    }
    /* An extension with no bytes has no elements. */
    assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, NULL, 0u) ==
           RTP_STATUS_OK);
    expect_end(&iterator);

    /* Cryptex profiles keep the element layout of their RFC 8285 counterparts. */
    {
        const uint8_t bytes[] = {0x21u, 0x01u, 0x02u, 0x00u};
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 2u, bytes + 1u, 2u);
        expect_end(&iterator);
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        expect_element(&iterator, 0x21u, bytes + 2u, 1u);
        expect_end(&iterator);
    }

    /* Errors leave the iterator and the element unchanged. */
    {
        const uint8_t bytes[] = {0x10u, 0xaau, 0x00u, 0x00u};
        const uint16_t unsupported[] = {0x0000u, 0xabcdu, 0x1010u, 0x2000u, 0xbedfu, 0xc1deu};

        memset(&iterator, 0xa5, sizeof(iterator));
        before = iterator;
        for (size_t index = 0u; index < sizeof(unsupported) / sizeof(unsupported[0]); ++index)
        {
            assert(rtp_extension_iterator_init(&iterator, unsupported[index], bytes,
                                               sizeof(bytes)) == RTP_STATUS_UNSUPPORTED_PROFILE);
        }
        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, NULL, 4u) ==
               RTP_STATUS_INVALID_ARGUMENT);
        for (size_t bad_size = 1u; bad_size < 4u; ++bad_size)
        {
            assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                               bad_size) == RTP_STATUS_INVALID_ARGUMENT);
            assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_TWO_BYTE, bytes,
                                               bad_size) == RTP_STATUS_INVALID_ARGUMENT);
        }
        assert(rtp_extension_iterator_init(&iterator, 0x1234u, bytes, 1u) ==
               RTP_STATUS_UNSUPPORTED_PROFILE);
        assert(memcmp(&iterator, &before, sizeof(iterator)) == 0);
        assert(rtp_extension_iterator_init(NULL, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_INVALID_ARGUMENT);

        assert(rtp_extension_iterator_init(&iterator, RTP_EXTENSION_PROFILE_ONE_BYTE, bytes,
                                           sizeof(bytes)) == RTP_STATUS_OK);
        assert(rtp_extension_iterator_next(NULL, &element) == RTP_STATUS_INVALID_ARGUMENT);
        assert(rtp_extension_iterator_next(&iterator, NULL) == RTP_STATUS_INVALID_ARGUMENT);
        /* An iterator that init did not produce. */
        iterator.offset = sizeof(bytes) + 1u;
        assert(rtp_extension_iterator_next(&iterator, &element) == RTP_STATUS_INVALID_ARGUMENT);
        iterator.offset = 0u;
        iterator.data = NULL;
        assert(rtp_extension_iterator_next(&iterator, &element) == RTP_STATUS_INVALID_ARGUMENT);
    }
}

static void test_extension_write_errors(void)
{
    /* Enough two-byte elements of no data to fill 65,535 words, and one more. */
    static rtp_extension_element many[(size_t)UINT16_MAX * 4u / 2u + 1u];
    static const uint8_t data[RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE + 1u];
    uint8_t output[32];
    uint8_t before[sizeof(output)];
    size_t extension_size = 123u;
    size_t written = 0xfeedfaceu;
    rtp_extension_element element = {data, 1u, 1u};

    memset(output, 0xa5, sizeof(output));
    memcpy(before, output, sizeof(output));

#define EXPECT_WRITE_FAILS(profile, elements, count, capacity, status)                             \
    do                                                                                             \
    {                                                                                              \
        assert(rtp_extension_write((profile), (elements), (count), output, (capacity),             \
                                   &written) == (status));                                         \
        assert(memcmp(output, before, sizeof(output)) == 0);                                       \
        assert(written == 0xfeedfaceu);                                                            \
    } while (0)

    /* One-byte elements carry IDs 1-14 and 1-16 bytes. */
    element.id = 0u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_FIELD_OUT_OF_RANGE);
    element.id = 15u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_FIELD_OUT_OF_RANGE);
    element.id = 1u;
    element.size = 0u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_FIELD_OUT_OF_RANGE);
    element.size = RTP_EXTENSION_ONE_BYTE_MAX_ELEMENT_SIZE + 1u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_FIELD_OUT_OF_RANGE);

    /* Two-byte elements carry IDs 1-255 and 0-255 bytes. */
    element.id = 0u;
    element.size = 1u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_TWO_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_FIELD_OUT_OF_RANGE);
    element.id = 1u;
    element.size = RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE + 1u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_TWO_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_FIELD_OUT_OF_RANGE);
    element.size = 1u;

    /* Cryptex profiles are the SRTP layer's to produce. */
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE_CRYPTEX, &element, 1u, sizeof(output),
                       RTP_STATUS_UNSUPPORTED_PROFILE);
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_TWO_BYTE_CRYPTEX, &element, 1u, sizeof(output),
                       RTP_STATUS_UNSUPPORTED_PROFILE);
    EXPECT_WRITE_FAILS(0x1234u, &element, 1u, sizeof(output), RTP_STATUS_UNSUPPORTED_PROFILE);

    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, 3u,
                       RTP_STATUS_BUFFER_TOO_SMALL);
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, NULL, 1u, sizeof(output),
                       RTP_STATUS_INVALID_ARGUMENT);
    element.data = NULL;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_INVALID_ARGUMENT);
    /* Element data inside the bytes the call writes. */
    element.data = output + 1u;
    EXPECT_WRITE_FAILS(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, sizeof(output),
                       RTP_STATUS_INVALID_ARGUMENT);
    element.data = data;
    assert(rtp_extension_write(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, NULL, sizeof(output),
                               &written) == RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_extension_write(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, output, sizeof(output),
                               NULL) == RTP_STATUS_INVALID_ARGUMENT);
    /* A null pointer is reported before the profile and elements are checked. */
    assert(rtp_extension_write(0x1234u, &element, 1u, NULL, sizeof(output), &written) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_extension_write(0x1234u, &element, 1u, output, sizeof(output), NULL) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(rtp_extension_size(0x1234u, &element, 1u, NULL) == RTP_STATUS_INVALID_ARGUMENT);
    element.id = 0u;
    assert(rtp_extension_write(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, NULL, sizeof(output),
                               &written) == RTP_STATUS_INVALID_ARGUMENT);
    element.id = 1u;
    assert(written == 0xfeedfaceu);
    assert(memcmp(output, before, sizeof(output)) == 0);

#undef EXPECT_WRITE_FAILS

    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, 1u, NULL) ==
           RTP_STATUS_INVALID_ARGUMENT);
    assert(extension_size == 123u);

    /* The extension length field counts 32-bit words in 16 bits: 1,020 elements of 257 bytes
     * fill 65,535 words exactly, and one more does not fit. */
    for (size_t index = 0u; index < sizeof(many) / sizeof(many[0]); ++index)
    {
        many[index].data = data;
        many[index].size = RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE;
        many[index].id = 1u;
    }
    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_TWO_BYTE, many, 1020u, &extension_size) ==
           RTP_STATUS_OK);
    assert(extension_size == (size_t)UINT16_MAX * 4u);
    extension_size = 123u;
    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_TWO_BYTE, many, 1021u, &extension_size) ==
           RTP_STATUS_LIMIT_EXCEEDED);
    assert(extension_size == 123u);

    /* 131,070 elements of two bytes fill 65,535 words exactly; 131,071 are too many. */
    for (size_t index = 0u; index < sizeof(many) / sizeof(many[0]); ++index)
    {
        many[index] = (rtp_extension_element){NULL, 0u, 1u};
    }
    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_TWO_BYTE, many,
                              sizeof(many) / sizeof(many[0]) - 1u,
                              &extension_size) == RTP_STATUS_OK);
    assert(extension_size == (size_t)UINT16_MAX * 4u);
    extension_size = 123u;
    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_TWO_BYTE, many, sizeof(many) / sizeof(many[0]),
                              &extension_size) == RTP_STATUS_LIMIT_EXCEEDED);
    assert(extension_size == 123u);

    /* A count that cannot fit is rejected before any element is read. */
    assert(rtp_extension_size(RTP_EXTENSION_PROFILE_TWO_BYTE, &element, SIZE_MAX,
                              &extension_size) == RTP_STATUS_LIMIT_EXCEEDED);
    assert(rtp_extension_write(RTP_EXTENSION_PROFILE_ONE_BYTE, &element, SIZE_MAX, output,
                               sizeof(output), &written) == RTP_STATUS_LIMIT_EXCEEDED);
    assert(extension_size == 123u);
}

int main(void)
{
    test_frame_packets();
    test_wire_feature_fixture();
    test_maximum_extension_size();
    test_csrc_counts();
    test_extension_padding_and_empty_payload();
    test_malformed_packets();
    test_reserved_payload_types();
    test_header_size();
    test_write_failures_leave_outputs_unchanged();
    test_write_rejects_overlapping_input();
    test_write_uses_payload_in_place();
    test_argument_and_limit_errors();
    test_extension_one_byte();
    test_extension_two_byte();
    test_extension_iterator_rules();
    test_extension_write_errors();
    test_rfc9335_vectors();
    return 0;
}
