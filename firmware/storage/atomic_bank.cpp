#include "atomic_bank.hpp"
#include "common/mr_freestanding.hpp"

namespace mr::storage {

namespace {
inline uint32_t rd32(const uint8_t* p, uint32_t off) noexcept {
    return uint32_t(p[off]) | (uint32_t(p[off + 1]) << 8) |
           (uint32_t(p[off + 2]) << 16) | (uint32_t(p[off + 3]) << 24);
}
inline void wr32(uint8_t* p, uint32_t off, uint32_t v) noexcept {
    p[off + 0] = uint8_t(v & 0xFFu);
    p[off + 1] = uint8_t((v >> 8) & 0xFFu);
    p[off + 2] = uint8_t((v >> 16) & 0xFFu);
    p[off + 3] = uint8_t((v >> 24) & 0xFFu);
}
}  // namespace

uint32_t crc32_ieee(const uint8_t* data, uint32_t len) noexcept {
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; ++i) {
        c ^= data[i];
        for (uint32_t b = 0; b < 8; ++b) {
            c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return c ^ 0xFFFFFFFFu;
}

bool AtomicPresetBank::validate_record(const uint8_t* rec, uint32_t expected_slot) const noexcept {
    if (!rec || expected_slot >= kMaxPresets) return false;
    if (rd32(rec, 0) != kPresetMagic) return false;
    if (rd32(rec, 4) != kPresetVersion) return false;
    if (rd32(rec, 8) != expected_slot) return false;
    if (rd32(rec, 12) == 0u) return false;  // generation must be >= 1
    if (rd32(rec, 16) != sizeof(PresetPayload)) return false;
    if (rd32(rec, kRecordBytes - 4) != kPresetCommit) return false;
    const uint32_t expected_crc = rd32(rec, kRecordBytes - 8);
    if (crc32_ieee(rec, kRecordBytes - 8) != expected_crc) return false;
    return true;
}

BankResult AtomicPresetBank::load(uint32_t slot,
                                  PresetPayload& out,
                                  uint8_t* scratch_a,
                                  uint8_t* scratch_b,
                                  uint32_t* active_copy,
                                  uint32_t* generation) const noexcept {
    if (slot >= kMaxPresets || !scratch_a || !scratch_b || scratch_a == scratch_b || !io_.read) {
        return BankResult::Invalid;
    }
    const uint32_t addr_a = base_ + slot * 2u * kRecordBytes;
    const uint32_t addr_b = addr_a + kRecordBytes;
    if (!io_.read(io_.ctx, addr_a, scratch_a, kRecordBytes) ||
        !io_.read(io_.ctx, addr_b, scratch_b, kRecordBytes)) {
        return BankResult::IoError;
    }
    const bool va = validate_record(scratch_a, slot);
    const bool vb = validate_record(scratch_b, slot);
    if (!va && !vb) return BankResult::Empty;

    uint32_t chosen = 0;
    if (!va || (vb && rd32(scratch_b, 12) > rd32(scratch_a, 12))) {
        chosen = 1;
    }
    const uint8_t* src = chosen ? scratch_b : scratch_a;
    mr::mem::copy(&out, src + 32, sizeof(PresetPayload));
    if (active_copy) *active_copy = chosen;
    if (generation) *generation = rd32(src, 12);
    return BankResult::Ok;
}

BankResult AtomicPresetBank::save(uint32_t slot,
                                  const PresetPayload& payload,
                                  uint8_t* scratch_a,
                                  uint8_t* scratch_b) noexcept {
    if (slot >= kMaxPresets || !scratch_a || !scratch_b || scratch_a == scratch_b ||
        !io_.read || !io_.erase_4k || !io_.program_page) {
        return BankResult::Invalid;
    }
    if (payload.base_graph.stage_count > dsp::kMaxStages ||
        payload.scene_count == 0 || payload.scene_count > kMaxScenes) {
        return BankResult::Invalid;
    }

    PresetPayload existing{};
    uint32_t active_copy = 1;
    uint32_t prev_gen = 0;
    const BankResult r = load(slot, existing, scratch_a, scratch_b, &active_copy, &prev_gen);
    if (r != BankResult::Ok && r != BankResult::Empty) return r;
    if (prev_gen == 0xFFFFFFFFu) return BankResult::Exhausted;

    // Build canonical 16 KiB image in scratch_a (with commit word left 0xFFFFFFFF until verified!)
    mr::mem::set(scratch_a, 0xFF, kRecordBytes);
    wr32(scratch_a, 0, kPresetMagic);
    wr32(scratch_a, 4, kPresetVersion);
    wr32(scratch_a, 8, slot);
    wr32(scratch_a, 12, prev_gen + 1u);
    wr32(scratch_a, 16, static_cast<uint32_t>(sizeof(PresetPayload)));
    wr32(scratch_a, 20, 0u);
    wr32(scratch_a, 24, 0u);
    wr32(scratch_a, 28, 0u);
    mr::mem::copy(scratch_a + 32, &payload, sizeof(PresetPayload));
    wr32(scratch_a, kRecordBytes - 8, crc32_ieee(scratch_a, kRecordBytes - 8));

    // Write ONLY to the INACTIVE copy so power loss preserves the previous valid copy
    const uint32_t target_copy = (r == BankResult::Ok) ? (active_copy ^ 1u) : 0u;
    const uint32_t target_addr = base_ + (slot * 2u + target_copy) * kRecordBytes;

    // Step 1: Erase 4x 4 KiB sectors
    for (uint32_t off = 0; off < kRecordBytes; off += kSectorBytes) {
        if (!io_.erase_4k(io_.ctx, target_addr + off)) return BankResult::IoError;
    }
    // Step 2: Program all pages EXCEPT leaving commit word 0xFFFFFFFF
    for (uint32_t off = 0; off < kRecordBytes; off += kPageBytes) {
        if (!io_.program_page(io_.ctx, target_addr + off, scratch_a + off, kPageBytes)) {
            return BankResult::IoError;
        }
    }
    // Step 3: Mandatory full readback verification BEFORE commit (catches NOR FIFO corruption!)
    if (!io_.read(io_.ctx, target_addr, scratch_b, kRecordBytes)) return BankResult::IoError;
    if (mr::mem::cmp(scratch_a, scratch_b, kRecordBytes) != 0) return BankResult::VerifyError;

    // Step 4: Write 4-byte commit marker and re-verify
    wr32(scratch_a, kRecordBytes - 4, kPresetCommit);
    const uint32_t last_page = kRecordBytes - kPageBytes;
    if (!io_.program_page(io_.ctx, target_addr + last_page, scratch_a + last_page, kPageBytes)) {
        return BankResult::IoError;
    }
    if (!io_.read(io_.ctx, target_addr, scratch_b, kRecordBytes)) return BankResult::IoError;
    if (mr::mem::cmp(scratch_a, scratch_b, kRecordBytes) != 0 || !validate_record(scratch_b, slot)) {
        return BankResult::VerifyError;
    }
    return BankResult::Ok;
}

}  // namespace mr::storage
