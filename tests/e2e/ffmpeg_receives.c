/* SPDX-License-Identifier: Apache-2.0 */
/* librtp writes an L16 stream that uses every header feature: 0 to 15 CSRCs, one-byte,
 * two-byte, and empty header extensions, padding up to 255 bytes, payloads built in place, and
 * sequence numbers and timestamps that wrap. ffmpeg receives it over UDP and decodes it to raw
 * samples. The test passes when ffmpeg's samples equal the payload bytes that were sent, which
 * needs every CSRC list, extension, and padding to be skipped exactly.
 *
 * Usage: rtp_e2e_ffmpeg_receives <ffmpeg> <work directory> */
#include "e2e.h"

#include <rtp/rtp.h>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define PAYLOAD_TYPE 97u
#define SAMPLES_PER_PACKET 80u
#define PAYLOAD_SIZE (SAMPLES_PER_PACKET * 2u)
#define PACKET_COUNT 40u   /* 0.4 s at 8 kHz. */
#define DECODED_SIZE 4800u /* ffmpeg stops after 0.3 s. */

static uint8_t audio[PACKET_COUNT * PAYLOAD_SIZE];
static uint8_t decoded[sizeof(audio)];

static int can_bind(uint16_t port)
{
    const struct sockaddr_in address = e2e_loopback(port);
    const int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
    int result;
    int error;

    assert(socket_fd >= 0);
    result = bind(socket_fd, (const struct sockaddr *)&address, sizeof(address));
    error = errno;
    close(socket_fd);
    if (result != 0)
    {
        assert(error == EADDRINUSE);
    }
    return result == 0;
}

/* An even port whose successor is free too, for ffmpeg's RTP and RTCP sockets. */
static uint16_t free_port_pair(void)
{
    for (int attempt = 0; attempt < 100; ++attempt)
    {
        struct sockaddr_in address = e2e_loopback(0);
        socklen_t address_size = sizeof(address);
        const int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
        uint16_t port;

        assert(socket_fd >= 0);
        assert(bind(socket_fd, (const struct sockaddr *)&address, sizeof(address)) == 0);
        assert(getsockname(socket_fd, (struct sockaddr *)&address, &address_size) == 0);
        close(socket_fd);
        port = ntohs(address.sin_port);
        if (port % 2u == 0u && port < UINT16_MAX && can_bind(port) && can_bind(port + 1u))
        {
            return port;
        }
    }
    assert(0);
    return 0u;
}

static void write_sdp(const char *path, uint16_t port)
{
    FILE *file = fopen(path, "w");

    assert(file != NULL);
    fprintf(file,
            "v=0\r\no=- 0 0 IN IP4 127.0.0.1\r\ns=librtp\r\nc=IN IP4 127.0.0.1\r\nt=0 0\r\n"
            "m=audio %u RTP/AVP %u\r\na=rtpmap:%u L16/8000/1\r\n",
            (unsigned)port, PAYLOAD_TYPE, PAYLOAD_TYPE);
    assert(fclose(file) == 0);
}

/* Writes packet `index` of the stream into datagram and returns its size. */
static size_t write_packet(size_t index, uint8_t *datagram, size_t capacity)
{
    static const uint32_t csrcs[RTP_MAX_CSRC_COUNT] = {
        1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 0xffffffffu,
    };
    const rtp_extension_element one_byte[] = {{audio, 1u, 1u}, {audio + 1u, 16u, 14u}};
    const rtp_extension_element two_byte[] = {{NULL, 0u, 1u}, {audio, 255u, 255u}};
    const uint8_t *payload = audio + index * PAYLOAD_SIZE;
    uint8_t extension[300];
    rtp_packet packet = {0};
    size_t written = 0u;

    packet.csrcs = csrcs;
    packet.csrc_count = (uint8_t)(index % (RTP_MAX_CSRC_COUNT + 1u));
    packet.sequence_number = (uint16_t)(65520u + index);
    packet.timestamp = 0xffffff00u + (uint32_t)(index * SAMPLES_PER_PACKET);
    packet.ssrc = 0x4c525450u;
    packet.payload_type = PAYLOAD_TYPE;
    packet.marker = (uint8_t)(index % 5u == 0u);
    packet.padding_size = (uint8_t)(index * 37u % 256u);
    switch (index % 4u)
    {
    case 1u:
        packet.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
        assert(rtp_extension_write(packet.extension_profile, one_byte, 2u, extension,
                                   sizeof(extension), &packet.extension_size) == RTP_STATUS_OK);
        break;
    case 2u:
        packet.extension_profile = (uint16_t)(RTP_EXTENSION_PROFILE_TWO_BYTE | (index & 0x0fu));
        assert(rtp_extension_write(packet.extension_profile, two_byte, 2u, extension,
                                   sizeof(extension), &packet.extension_size) == RTP_STATUS_OK);
        break;
    case 3u:
        packet.extension_profile = RTP_EXTENSION_PROFILE_ONE_BYTE;
        break;
    default:
        break;
    }
    packet.extension_present = (uint8_t)(index % 4u != 0u);
    packet.extension_data = extension;
    packet.payload_size = PAYLOAD_SIZE;
    if (index % 2u == 1u)
    {
        /* Built in place, behind the header. */
        size_t header_size = 0u;

        assert(rtp_packet_header_size(&packet, &header_size) == RTP_STATUS_OK);
        assert(header_size + PAYLOAD_SIZE <= capacity);
        memcpy(datagram + header_size, payload, PAYLOAD_SIZE);
        packet.payload = datagram + header_size;
    }
    else
    {
        packet.payload = payload;
    }
    assert(rtp_packet_write(&packet, datagram, capacity, &written) == RTP_STATUS_OK);
    return written;
}

int main(int argc, char **argv)
{
    char sdp_path[512];
    char raw_path[512];
    uint16_t port;
    pid_t ffmpeg;
    int socket_fd;
    struct sockaddr_in destination;

    assert(argc == 3);
    e2e_path(sdp_path, sizeof(sdp_path), argv[2], "ffmpeg_receives.sdp");
    e2e_path(raw_path, sizeof(raw_path), argv[2], "ffmpeg_receives.raw");
    for (size_t index = 0u; index < sizeof(audio); ++index)
    {
        audio[index] = (uint8_t)(index * 31u + (index >> 8u));
    }

    port = free_port_pair();
    destination = e2e_loopback(port);
    write_sdp(sdp_path, port);
    {
        char *ffmpeg_argv[] = {
            argv[1],        "-hide_banner", "-loglevel", "error", "-nostdin", "-protocol_whitelist",
            "file,udp,rtp", "-i",           sdp_path,    "-t",    "0.3",      "-f",
            "s16be",        "-y",           raw_path,    NULL,
        };
        ffmpeg = e2e_spawn(ffmpeg_argv, NULL);
    }
    /* ffmpeg is listening once the port can no longer be bound. */
    for (int attempt = 0; can_bind(port); ++attempt)
    {
        assert(attempt < 1000);
        e2e_sleep_ms(10);
    }

    socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
    assert(socket_fd >= 0);
    for (size_t index = 0u; index < PACKET_COUNT; ++index)
    {
        uint8_t datagram[1500];
        const size_t size = write_packet(index, datagram, sizeof(datagram));

        assert(sendto(socket_fd, datagram, size, 0, (const struct sockaddr *)&destination,
                      sizeof(destination)) == (ssize_t)size);
        e2e_sleep_ms(1);
    }
    close(socket_fd);

    /* ffmpeg finishes in well under a second. It keeps waiting on packets it cannot decode, so a
     * broken writer shows up as this timeout. */
    assert(e2e_wait(ffmpeg, 5) == 0);
    assert(e2e_read_file(raw_path, decoded, sizeof(decoded)) == DECODED_SIZE);
    assert(memcmp(decoded, audio, DECODED_SIZE) == 0);
    printf("ffmpeg decoded %u bytes as sent\n", DECODED_SIZE);
    return 0;
}
