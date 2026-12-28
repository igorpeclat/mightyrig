#pragma once
#include "../dsp/graph.hpp"
#include <stdint.h>

namespace mr::storage {

constexpr uint32_t kPresetMagic = 0x5052524Du;   // "MRRP"
constexpr uint32_t kPresetVersion = 1;
constexpr uint32_t kPresetCommit = 0x54494D43u;  // "CMIT"
constexpr uint32_t kMaxPresets = 32;
constexpr uint32_t kMaxScenes = 4;
constexpr uint32_t kRecordBytes = 16384;         // 16 KiB per copy (4x 4KiB sectors)
constexpr uint32_t kSectorBytes = 4096;
constexpr uint32_t kPageBytes = 256;

struct SceneData {
    char name[16]{};
    uint8_t enabled_mask_lo = 0;  // stages 0..7
    uint8_t enabled_mask_hi = 0;  // stages 8..15
    uint8_t reserved[2]{};
    float params[dsp::kMaxStages][dsp::kMaxParams]{};
    float master_db = 0.0f;
};

struct PresetPayload {
    char name[24]{};
    uint8_t nam_slot = 0xFF;     // 0..14 or 0xFF=none
    uint8_t ir_slot = 0xFF;      // 0..7 or 0xFF=none
    uint8_t active_scene = 0;
    uint8_t scene_count = 1;
    float bpm = 120.0f;
    dsp::GraphConfig base_graph{};
    SceneData scenes[kMaxScenes]{};
};

static_assert(sizeof(PresetPayload) < kRecordBytes - 128,
              "PresetPayload must comfortably fit inside 16 KiB dual-copy record");

uint32_t crc32_ieee(const uint8_t* data, uint32_t len) noexcept;

}  // namespace mr::storage
