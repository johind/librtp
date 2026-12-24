/* SPDX-License-Identifier: Apache-2.0 */
/* ffmpeg sends an L16 stream over UDP, with its RTCP on the same port (RFC 5761), and saves a raw
 * copy of the same audio. librtp parses every datagram that arrives. The test passes when each
 * RTCP packet is rejected, each RTP packet follows the one before it, and the payloads joined in
 * order equal ffmpeg's raw copy.
 *
 * Usage: rtp_e2e_ffmpeg_sends <ffmpeg> <work directory> */
#include "e2e.h"

#include <rtp/rtp.h>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define MAX_DATAGRAMS 256u
#define MAX_DATAGRAM_SIZE 1500u
#define AUDIO_CAPACITY 65536u

static uint8_t datagrams[MAX_DATAGRAMS][MAX_DATAGRAM_SIZE];
static size_t datagram_sizes[MAX_DATAGRAMS];
static uint8_t reference[AUDIO_CAPACITY];
static uint8_t joined[AUDIO_CAPACITY];

/* Receives until ffmpeg has exited and the socket has been quiet for one timeout. */
static size_t receive_all(int socket_fd, pid_t ffmpeg)
{
    size_t count = 0u;
    int exited = 0;
    int status = 0;

    for (int idle = 0;; ++idle)
    {
        const ssize_t size = recv(socket_fd, datagrams[count], sizeof(datagrams[count]), 0);

        if (size >= 0)
        {
            datagram_sizes[count++] = (size_t)size;
            assert(count < MAX_DATAGRAMS);
            idle = 0;
            continue;
        }
        assert(errno == EAGAIN || errno == EWOULDBLOCK);
        if (exited)
        {
            break;
        }
        exited = e2e_exited(ffmpeg, &status);
        assert(idle < 150); /* 30 s at 200 ms per timeout. */
    }
    assert(status == 0);
    return count;
}

static unsigned read_payload_type(const char *sdp_path)
{
    uint8_t sdp[4096];
    const size_t size = e2e_read_file(sdp_path, sdp, sizeof(sdp) - 1u);
    const char *rtpmap;

    sdp[size] = 0u;
    rtpmap = strstr((const char *)sdp, "a=rtpmap:");
    assert(rtpmap != NULL);
    return (unsigned)strtoul(rtpmap + strlen("a=rtpmap:"), NULL, 10);
}

int main(int argc, char **argv)
{
    const struct timeval timeout = {0, 200000};
    const int receive_buffer = 1 << 20;
    struct sockaddr_in address = e2e_loopback(0);
    socklen_t address_size = sizeof(address);
    char sdp_path[512];
    char raw_path[512];
    char url[128];
    size_t count;
    size_t reference_size;
    size_t joined_size = 0u;
    size_t rtp_count = 0u;
    size_t rtcp_count = 0u;
    unsigned payload_type;
    rtp_packet_view previous = {0};
    int socket_fd;

    assert(argc == 3);
    e2e_path(sdp_path, sizeof(sdp_path), argv[2], "ffmpeg_sends.sdp");
    e2e_path(raw_path, sizeof(raw_path), argv[2], "ffmpeg_sends.raw");

    socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
    assert(socket_fd >= 0);
    assert(bind(socket_fd, (const struct sockaddr *)&address, sizeof(address)) == 0);
    assert(getsockname(socket_fd, (struct sockaddr *)&address, &address_size) == 0);
    assert(setsockopt(socket_fd, SOL_SOCKET, SO_RCVBUF, &receive_buffer, sizeof(receive_buffer)) ==
           0);
    assert(setsockopt(socket_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    snprintf(url, sizeof(url), "rtp://127.0.0.1:%u?rtcpport=%u&pkt_size=172",
             (unsigned)ntohs(address.sin_port), (unsigned)ntohs(address.sin_port));

    {
        char *ffmpeg_argv[] = {
            argv[1],  "-hide_banner", "-loglevel",
            "error",  "-nostdin",     "-f",
            "lavfi",  "-i",           "aevalsrc=exprs=sin(2*PI*440*t):s=8000:d=0.5",
            "-c:a",   "pcm_s16be",    "-f",
            "rtp",    "-sdp_file",    sdp_path,
            url,      "-c:a",         "pcm_s16be",
            "-f",     "s16be",        "-y",
            raw_path, NULL,
        };
        count = receive_all(socket_fd, e2e_spawn(ffmpeg_argv, NULL));
    }
    close(socket_fd);
    payload_type = read_payload_type(sdp_path);
    reference_size = e2e_read_file(raw_path, reference, sizeof(reference));

    for (size_t index = 0u; index < count; ++index)
    {
        const uint8_t *datagram = datagrams[index];
        rtp_packet_view view;
        const rtp_status status = rtp_packet_parse(datagram, datagram_sizes[index], &view);

        /* RTCP sender reports and the like: second octet 200-204 (RFC 3550 Section 12). */
        if (status == RTP_STATUS_RESERVED_PAYLOAD_TYPE)
        {
            assert(datagram[1] >= 200u && datagram[1] <= 204u);
            ++rtcp_count;
            continue;
        }
        assert(status == RTP_STATUS_OK);
        assert(view.payload_type == payload_type);
        assert(view.csrc_count == 0u && view.extension_present == 0u && view.padding_size == 0u);
        if (rtp_count != 0u)
        {
            /* Two bytes per mono L16 sample, one timestamp tick per sample (RFC 3551). */
            assert(view.ssrc == previous.ssrc);
            assert(view.sequence_number == (uint16_t)(previous.sequence_number + 1u));
            assert(view.timestamp == previous.timestamp + (uint32_t)(previous.payload_size / 2u));
        }
        assert(joined_size + view.payload_size <= sizeof(joined));
        memcpy(joined + joined_size, view.payload, view.payload_size);
        joined_size += view.payload_size;
        previous = view;
        ++rtp_count;
    }

    printf("%zu RTP and %zu RTCP packets, %zu payload bytes\n", rtp_count, rtcp_count, joined_size);
    assert(rtcp_count != 0u);
    assert(rtp_count >= 20u);
    assert(reference_size == 8000u && joined_size == reference_size);
    assert(memcmp(joined, reference, joined_size) == 0);
    return 0;
}
