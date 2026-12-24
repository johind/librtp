// SPDX-License-Identifier: Apache-2.0
import CRTP
import Testing

/// Swift can import the header, call the functions, and read the macros.
@Test func writesAndParsesAPacket() {
    let payload: [UInt8] = [1, 2, 3]
    var header = rtp_header()
    var datagram = [UInt8](repeating: 0, count: Int(RTP_FIXED_HEADER_SIZE) + payload.count)
    var size = 0
    var view = rtp_packet_view()

    header.payload_type = 96
    header.sequence_number = 7
    #expect(rtp_packet_write(&header, payload, payload.count, &datagram, datagram.count, &size) == RTP_STATUS_OK)
    #expect(datagram == [0x80, 96, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3])
    #expect(rtp_packet_parse(datagram, size, &view) == RTP_STATUS_OK)
    #expect(view.sequence_number == 7 && view.payload_size == 3)
}
