#include "control_proto.hpp"
#include "../storage/preset_schema.hpp"
#include "common/mr_freestanding.hpp"

namespace mr::proto {

namespace {
uint32_t frame_crc(const uint8_t* hdr12, const uint8_t* payload, uint16_t len) noexcept {
    uint32_t c = 0xFFFFFFFFu;
    auto feed = [&](const uint8_t* p, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i) {
            c ^= p[i];
            for (uint32_t b = 0; b < 8; ++b) {
                c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
            }
        }
    };
    feed(hdr12, 12);
    if (len > 0 && payload) feed(payload, len);
    return c ^ 0xFFFFFFFFu;
}
}  // namespace

uint32_t encode_frame(Opcode op,
                      uint8_t flags,
                      uint32_t seq,
                      const uint8_t* payload,
                      uint16_t payload_len,
                      uint8_t* out_buf,
                      uint32_t out_cap) noexcept {
    if (!out_buf || payload_len > kMaxPayloadBytes || out_cap < kHeaderBytes + payload_len) {
        return 0;
    }
    if (payload_len > 0 && !payload) return 0;

    FrameHeader hdr{};
    hdr.magic = kFrameMagic;
    hdr.opcode = static_cast<uint8_t>(op);
    hdr.flags = flags;
    hdr.length = payload_len;
    hdr.seq = seq;
    mr::mem::copy(out_buf, &hdr, 12);
    hdr.crc32 = frame_crc(out_buf, payload, payload_len);
    mr::mem::copy(out_buf + 12, &hdr.crc32, 4);
    if (payload_len > 0) {
        mr::mem::copy(out_buf + kHeaderBytes, payload, payload_len);
    }
    return kHeaderBytes + payload_len;
}

bool decode_frame(const uint8_t* in_buf,
                  uint32_t in_len,
                  FrameHeader& hdr_out,
                  const uint8_t*& payload_out) noexcept {
    if (!in_buf || in_len < kHeaderBytes) return false;
    mr::mem::copy(&hdr_out, in_buf, kHeaderBytes);
    if (hdr_out.magic != kFrameMagic || hdr_out.length > kMaxPayloadBytes) return false;
    if (in_len != kHeaderBytes + hdr_out.length) return false;
    const uint8_t* pay = (hdr_out.length > 0) ? (in_buf + kHeaderBytes) : nullptr;
    if (frame_crc(in_buf, pay, hdr_out.length) != hdr_out.crc32) return false;
    payload_out = pay;
    return true;
}

}  // namespace mr::proto
