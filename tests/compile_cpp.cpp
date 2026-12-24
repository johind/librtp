/* SPDX-License-Identifier: Apache-2.0 */
#include <rtp/rtp.h>

int main()
{
    rtp_header header{};
    size_t header_size = 0u;

    return rtp_header_size(&header, &header_size) == RTP_STATUS_OK &&
                   header_size == RTP_FIXED_HEADER_SIZE
               ? 0
               : 1;
}
