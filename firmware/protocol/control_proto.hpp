#pragma once
#include <stdint.h>

namespace mr::proto {

constexpr uint32_t kFrameMagic = 0x3130524Du;  // "MR01"
constexpr uint32_t kHeaderBytes = 16;
constexpr uint32_t kMaxPayloadBytes = 512;

enum class Opcode : uint8_t {
    Ping = 0x01,
    GetInfo = 0x02,
    GetTelemetry = 0x03,
    SetBlockParam = 0x10,
    ToggleBlock = 0x11,
    SelectScene = 0x12,
    GetTuner = 0x13,
    SetGraphTopology = 0x14,
    SetMasterVol = 0x15,
    SetStageFull = 0x16,
    LoadPreset = 0x20,
    SavePreset = 0x21,
    SetLooper = 0x22,
    SetSplitJoin = 0x23,
    UploadNamChunk = 0x30,
    UploadIrChunk = 0x31,
    EnterSafeMode = 0x7E,
    Error = 0xFF,
};

struct FrameHeader {
    uint32_t magic;
    uint8_t opcode;
    uint8_t flags;
    uint16_t length;
    uint32_t seq;
    uint32_t crc32;  // IEEE CRC-32 over header[0..11] + payload[0..length-1]
};

static_assert(sizeof(FrameHeader) == kHeaderBytes);

uint32_t encode_frame(Opcode op,
                      uint8_t flags,
                      uint32_t seq,
                      const uint8_t* payload,
                      uint16_t payload_len,
                      uint8_t* out_buf,
                      uint32_t out_cap) noexcept;

bool decode_frame(const uint8_t* in_buf,
                  uint32_t in_len,
                  FrameHeader& hdr_out,
                  const uint8_t*& payload_out) noexcept;

}  // namespace mr::proto
