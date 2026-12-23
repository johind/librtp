/* SPDX-License-Identifier: Apache-2.0 */
#include <rtp/rtp.h>

int main(void)
{
    rtp_packet packet = {0};
    size_t packet_size = 0u;

    return rtp_packet_size(&packet, &packet_size) == RTP_STATUS_OK &&
                   packet_size == RTP_FIXED_HEADER_SIZE
               ? 0
               : 1;
}
