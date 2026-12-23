/* SPDX-License-Identifier: Apache-2.0 */
/* librtp writes packets that cover each header field at its limits and RFC 8285 elements in both
 * forms into a pcap file. tshark dissects them, and the test compares every field it reports with
 * the value the packet was described with. The expected values come from those descriptions, not
 * from librtp, so a writer bug cannot confirm itself.
 *
 * Usage: rtp_e2e_wireshark_dissects <tshark> <work directory> */
#include "e2e.h"

#include <rtp/rtp.h>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define RTP_PORT 5004u

static const char *const fields[] = {
    "rtp.version",
    "rtp.padding",
    "rtp.ext",
    "rtp.cc",
    "rtp.marker",
    "rtp.p_type",
    "rtp.seq",
    "rtp.timestamp",
    "rtp.ssrc",
    "rtp.csrc.item",
    "rtp.ext.profile",
    "rtp.ext.len",
    "rtp.ext.rfc5285.id",
    "rtp.ext.rfc5285.len",
    "rtp.ext.rfc5285.data",
    "rtp.ext.rfc5285.appbits",
    "rtp.padding.count",
    "rtp.payload",
};

typedef struct dissect_case
{
    const rtp_extension_element *elements;
    size_t element_count;
    size_t payload_size;
    uint32_t timestamp;
    uint32_t ssrc;
    uint16_t sequence_number;
    uint16_t extension_profile; /* 0 for no extension. */
    uint8_t payload_type;
    uint8_t marker;
    uint8_t csrc_count;
    uint8_t padding_size;
    uint8_t in_place;
} dissect_case;

static const uint32_t csrcs[RTP_MAX_CSRC_COUNT] = {
    0x00000001u, 0x10000000u, 0xfffffffeu, 4u,  5u,  6u,  7u,          8u,
    9u,          10u,         11u,         12u, 13u, 14u, 0xffffffffu,
};
static uint8_t bytes[256];

static void append(char *text, size_t capacity, const char *format, ...)
{
    const size_t used = strlen(text);
    va_list arguments;
    int length;

    va_start(arguments, format);
    length = vsnprintf(text + used, capacity - used, format, arguments);
    va_end(arguments);
    assert(length >= 0 && (size_t)length < capacity - used);
}

static void append_hex(char *text, size_t capacity, const uint8_t *data, size_t size)
{
    for (size_t index = 0u; index < size; ++index)
    {
        append(text, capacity, "%02x", data[index]);
    }
}

static const char *boolean(int value) { return value ? "True" : "False"; }

/* The tab-separated line tshark prints for this packet, worked out from the description. */
static void expected_line(const dissect_case *packet, char *line, size_t capacity)
{
    const int two_byte = (packet->extension_profile & 0xfff0u) == RTP_EXTENSION_PROFILE_TWO_BYTE;
    size_t element_bytes = 0u;

    line[0] = '\0';
    append(line, capacity, "2\t%s\t%s\t%u\t%s\t%u\t%u\t%u\t0x%08x\t",
           boolean(packet->padding_size != 0u), boolean(packet->extension_profile != 0u),
           (unsigned)packet->csrc_count, boolean(packet->marker), (unsigned)packet->payload_type,
           (unsigned)packet->sequence_number, (unsigned)packet->timestamp, (unsigned)packet->ssrc);
    for (size_t index = 0u; index < packet->csrc_count; ++index)
    {
        append(line, capacity, "%s0x%08x", index == 0u ? "" : ",", (unsigned)csrcs[index]);
    }
    append(line, capacity, "\t");
    if (packet->extension_profile != 0u)
    {
        for (size_t index = 0u; index < packet->element_count; ++index)
        {
            element_bytes += (two_byte ? 2u : 1u) + packet->elements[index].size;
        }
        append(line, capacity, "0x%04x\t%u", (unsigned)packet->extension_profile,
               (unsigned)((element_bytes + 3u) / 4u));
    }
    else
    {
        append(line, capacity, "\t");
    }
    append(line, capacity, "\t");
    for (size_t index = 0u; index < packet->element_count; ++index)
    {
        append(line, capacity, "%s%u", index == 0u ? "" : ",",
               (unsigned)packet->elements[index].id);
    }
    append(line, capacity, "\t");
    for (size_t index = 0u; index < packet->element_count; ++index)
    {
        append(line, capacity, "%s%u", index == 0u ? "" : ",",
               (unsigned)packet->elements[index].size);
    }
    append(line, capacity, "\t");
    /* tshark lists no data for an element without any. */
    for (size_t index = 0u, listed = 0u; index < packet->element_count; ++index)
    {
        if (packet->elements[index].size != 0u)
        {
            append(line, capacity, "%s", listed++ == 0u ? "" : ",");
            append_hex(line, capacity, packet->elements[index].data, packet->elements[index].size);
        }
    }
    append(line, capacity, "\t");
    for (size_t index = 0u; two_byte && index < packet->element_count; ++index)
    {
        append(line, capacity, "%s%u", index == 0u ? "" : ",",
               (unsigned)(packet->extension_profile & 0x0fu));
    }
    append(line, capacity, "\t");
    if (packet->padding_size != 0u)
    {
        append(line, capacity, "%u", (unsigned)packet->padding_size);
    }
    append(line, capacity, "\t");
    append_hex(line, capacity, bytes, packet->payload_size);
    append(line, capacity, "\n");
}

static size_t write_case(const dissect_case *description, uint8_t *output, size_t capacity)
{
    uint8_t extension[1024];
    rtp_packet packet = {0};
    size_t written = 0u;

    packet.csrcs = csrcs;
    packet.csrc_count = description->csrc_count;
    packet.payload_size = description->payload_size;
    packet.payload = bytes;
    packet.timestamp = description->timestamp;
    packet.ssrc = description->ssrc;
    packet.sequence_number = description->sequence_number;
    packet.payload_type = description->payload_type;
    packet.marker = description->marker;
    packet.padding_size = description->padding_size;
    if (description->extension_profile != 0u)
    {
        packet.extension_present = 1u;
        packet.extension_profile = description->extension_profile;
        packet.extension_data = extension;
        assert(rtp_extension_write(description->extension_profile, description->elements,
                                   description->element_count, extension, sizeof(extension),
                                   &packet.extension_size) == RTP_STATUS_OK);
    }
    if (description->in_place)
    {
        size_t header_size = 0u;

        assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
        memcpy(output + header_size, bytes, description->payload_size);
        packet.payload = output + header_size;
    }
    assert(rtp_packet_write(&packet, output, capacity, &written) == RTP_STATUS_OK);
    return written;
}

static void put_u16_be(FILE *file, unsigned value)
{
    fputc((int)((value >> 8u) & 0xffu), file);
    fputc((int)(value & 0xffu), file);
}

static void put_u32_le(FILE *file, uint32_t value)
{
    for (unsigned shift = 0u; shift < 32u; shift += 8u)
    {
        fputc((int)((value >> shift) & 0xffu), file);
    }
}

/* One raw IPv4 record (link type 101) carrying the packet to the RTP port over UDP. */
static void write_record(FILE *file, uint32_t second, const uint8_t *packet, size_t size)
{
    const unsigned udp_size = (unsigned)(8u + size);
    const unsigned ip_size = 20u + udp_size;
    static const uint8_t loopback[4] = {127u, 0u, 0u, 1u};

    put_u32_le(file, second);
    put_u32_le(file, 0u);
    put_u32_le(file, ip_size);
    put_u32_le(file, ip_size);
    fputc(0x45, file);
    fputc(0, file);
    put_u16_be(file, ip_size);
    put_u16_be(file, 0u);
    put_u16_be(file, 0u);
    fputc(64, file);
    fputc(17, file);
    put_u16_be(file, 0u);
    fwrite(loopback, 1u, sizeof(loopback), file);
    fwrite(loopback, 1u, sizeof(loopback), file);
    put_u16_be(file, RTP_PORT);
    put_u16_be(file, RTP_PORT);
    put_u16_be(file, udp_size);
    put_u16_be(file, 0u);
    fwrite(packet, 1u, size, file);
}

int main(int argc, char **argv)
{
    const rtp_extension_element one_byte[] = {
        {bytes + 10u, 1u, 1u}, {bytes + 20u, 16u, RTP_EXTENSION_ONE_BYTE_MAX_ID}, {bytes, 3u, 7u}};
    const rtp_extension_element two_byte[] = {
        {NULL, 0u, 1u},
        {bytes + 3u, 2u, 15u},
        {bytes, RTP_EXTENSION_TWO_BYTE_MAX_ELEMENT_SIZE, 255u}};
    const rtp_extension_element single[] = {{bytes + 99u, 4u, 2u}};
    const dissect_case cases[] = {
        /* Every field zero, and a one-byte payload. */
        {NULL, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u},
        /* Every field at its maximum. */
        {NULL, 0u, 3u, UINT32_MAX, UINT32_MAX, UINT16_MAX, 0u, RTP_MAX_PAYLOAD_TYPE, 1u,
         RTP_MAX_CSRC_COUNT, 0u, 0u},
        /* One-byte elements at the ID and size limits, padding of one byte. */
        {one_byte, 3u, 5u, 90000u, 0x12345678u, 1000u, RTP_EXTENSION_PROFILE_ONE_BYTE, 96u, 0u, 2u,
         1u, 0u},
        /* Two-byte elements of 0 to 255 bytes, with appbits. */
        {two_byte, 3u, 8u, 1u, 2u, 3u, RTP_EXTENSION_PROFILE_TWO_BYTE | 5u, 111u, 1u, 0u, 0u, 0u},
        /* An empty extension, 255 bytes of padding, and no payload, next to the reserved types.
         * The marker stays clear here and below: Wireshark reads a set marker with a payload type
         * of 64-95 as RTCP, as RFC 5761 Section 4 asks of a receiver that shares the port. */
        {NULL, 0u, 0u, 7u, 8u, 9u, RTP_EXTENSION_PROFILE_ONE_BYTE, 71u, 0u, 0u, 255u, 0u},
        /* A payload built in place behind a CSRC and an extension. */
        {single, 1u, 200u, 0x80000000u, 0xcafebabeu, 0x8000u, RTP_EXTENSION_PROFILE_ONE_BYTE, 77u,
         0u, 1u, 3u, 1u},
    };
    char pcap_path[512];
    char output_path[512];
    static char expected[16384];
    static uint8_t dissected[16384];
    size_t dissected_size;
    FILE *pcap;

    assert(argc == 3);
    e2e_path(pcap_path, sizeof(pcap_path), argv[2], "wireshark_dissects.pcap");
    e2e_path(output_path, sizeof(output_path), argv[2], "wireshark_dissects.tsv");
    for (size_t index = 0u; index < sizeof(bytes); ++index)
    {
        bytes[index] = (uint8_t)(0xffu - index);
    }

    pcap = fopen(pcap_path, "wb");
    assert(pcap != NULL);
    put_u32_le(pcap, 0xa1b2c3d4u);
    put_u32_le(pcap, 0x00040002u); /* Version 2.4. */
    put_u32_le(pcap, 0u);
    put_u32_le(pcap, 0u);
    put_u32_le(pcap, 65535u);
    put_u32_le(pcap, 101u);
    for (size_t index = 0u; index < sizeof(cases) / sizeof(cases[0]); ++index)
    {
        uint8_t packet[1500];
        char line[4096];
        const size_t size = write_case(&cases[index], packet, sizeof(packet));

        write_record(pcap, (uint32_t)index, packet, size);
        expected_line(&cases[index], line, sizeof(line));
        append(expected, sizeof(expected), "%s", line);
    }
    assert(fclose(pcap) == 0);

    {
        char *tshark_argv[8u + 2u * sizeof(fields) / sizeof(fields[0]) + 1u];
        char decode_as[32];
        size_t count = 0u;

        snprintf(decode_as, sizeof(decode_as), "udp.port==%u,rtp", RTP_PORT);

        tshark_argv[count++] = argv[1];
        tshark_argv[count++] = "-r";
        tshark_argv[count++] = pcap_path;
        tshark_argv[count++] = "-d";
        tshark_argv[count++] = decode_as;
        tshark_argv[count++] = "-T";
        tshark_argv[count++] = "fields";
        tshark_argv[count++] = "-Eseparator=/t";
        for (size_t index = 0u; index < sizeof(fields) / sizeof(fields[0]); ++index)
        {
            tshark_argv[count++] = "-e";
            tshark_argv[count++] = (char *)fields[index];
        }
        tshark_argv[count] = NULL;
        assert(e2e_wait(e2e_spawn(tshark_argv, output_path), 60) == 0);
    }

    dissected_size = e2e_read_file(output_path, dissected, sizeof(dissected) - 1u);
    dissected[dissected_size] = 0u;
    if (strcmp((const char *)dissected, expected) != 0)
    {
        fprintf(stderr, "tshark dissected:\n%s\nexpected:\n%s", (const char *)dissected, expected);
        return 1;
    }
    printf("tshark dissected %zu packets as described\n", sizeof(cases) / sizeof(cases[0]));
    return 0;
}
