#include "looper.hpp"

namespace mr::dsp {

namespace {
constexpr int8_t kIndexTable[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
};

constexpr int16_t kStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

inline int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}
}  // namespace

uint8_t Looper::encode_nibble(int16_t sample, ImaState& st) noexcept {
    int32_t step = kStepTable[st.index];
    int32_t diff = static_cast<int32_t>(sample) - st.predictor;
    uint8_t nib = 0;
    if (diff < 0) {
        nib = 8;
        diff = -diff;
    }
    int32_t delta = step >> 3;
    if (diff >= step) { nib |= 4; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { nib |= 2; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { nib |= 1; delta += step; }

    st.predictor = clamp_i32(st.predictor + ((nib & 8) ? -delta : delta), -32768, 32767);
    st.index = clamp_i32(st.index + kIndexTable[nib], 0, 88);
    return nib;
}

int16_t Looper::decode_nibble(uint8_t nib, ImaState& st) noexcept {
    int32_t step = kStepTable[st.index];
    int32_t delta = step >> 3;
    if (nib & 4) delta += step;
    if (nib & 2) delta += step >> 1;
    if (nib & 1) delta += step >> 2;

    st.predictor = clamp_i32(st.predictor + ((nib & 8) ? -delta : delta), -32768, 32767);
    st.index = clamp_i32(st.index + kIndexTable[nib & 0x0Fu], 0, 88);
    return static_cast<int16_t>(st.predictor);
}

void Looper::attach_storage(uint8_t* buf, uint32_t capacity_bytes) noexcept {
    buf_ = buf;
    capacity_bytes_ = capacity_bytes;
    clear();
}

void Looper::clear() noexcept {
    length_samples_ = 0;
    pos_samples_ = 0;
    state_ = LooperState::Empty;
    enc_ = {};
    dec_ = {};
    overdub_enc_ = {};
    half_toggle_ = 0;
    last_sample_ = 0.0f;
}

void Looper::start_record() noexcept {
    if (!buf_ || capacity_bytes_ == 0) return;
    length_samples_ = 0;
    pos_samples_ = 0;
    enc_ = {};
    dec_ = {};
    overdub_enc_ = {};
    state_ = LooperState::Recording;
}

void Looper::start_play() noexcept {
    if (!buf_ || length_samples_ == 0) return;
    if (state_ == LooperState::Recording) {
        pos_samples_ = 0;
    }
    if (pos_samples_ >= length_samples_) pos_samples_ = 0;
    if (pos_samples_ == 0) dec_ = {};
    state_ = LooperState::Playing;
}

void Looper::start_overdub() noexcept {
    if (!buf_ || length_samples_ == 0) return;
    if (pos_samples_ >= length_samples_) pos_samples_ = 0;
    if (pos_samples_ == 0) {
        dec_ = {};
        overdub_enc_ = {};
    }
    state_ = LooperState::Overdubbing;
}

void Looper::stop() noexcept {
    if (length_samples_ == 0) {
        state_ = LooperState::Empty;
    } else {
        state_ = LooperState::Stopped;
        pos_samples_ = 0;
        dec_ = {};
        overdub_enc_ = {};
    }
}

uint8_t Looper::read_nibble(uint32_t sample_idx) const noexcept {
    const uint8_t b = buf_[sample_idx >> 1];
    return (sample_idx & 1u) ? (b >> 4) : (b & 0x0Fu);
}

void Looper::write_nibble(uint32_t sample_idx, uint8_t nib) noexcept {
    uint8_t& b = buf_[sample_idx >> 1];
    if (sample_idx & 1u) {
        b = static_cast<uint8_t>((b & 0x0Fu) | ((nib & 0x0Fu) << 4));
    } else {
        b = static_cast<uint8_t>((b & 0xF0u) | (nib & 0x0Fu));
    }
}

void Looper::process(StereoBlock& io, uint32_t frames) noexcept {
    if (!buf_ || capacity_bytes_ == 0 || state_ == LooperState::Empty || state_ == LooperState::Stopped) {
        return;
    }
    const uint32_t cap = max_samples();

    for (uint32_t i = 0; i < frames; ++i) {
        const float mono_in = clampf(0.5f * (sanitize_f32(io.l[i]) + sanitize_f32(io.r[i])), -1.0f, 1.0f);

        if (state_ == LooperState::Recording) {
            if (length_samples_ >= cap) {
                // Auto-transition to playback when memory is full
                pos_samples_ = 0;
                dec_ = {};
                state_ = LooperState::Playing;
            } else {
                const int16_t s16 = static_cast<int16_t>(mono_in * 32767.0f);
                write_nibble(length_samples_, encode_nibble(s16, enc_));
                ++length_samples_;
                pos_samples_ = length_samples_;
                continue;
            }
        }

        if (length_samples_ == 0) continue;

        float loop_out = last_sample_;
        const bool advance = !half_speed_ || ((half_toggle_++ & 1u) == 0);
        if (advance) {
            const uint32_t idx = reverse_ ? (length_samples_ - 1u - pos_samples_) : pos_samples_;
            if (pos_samples_ == 0) {
                dec_ = {};
                overdub_enc_ = {};
            }
            const int16_t decoded = decode_nibble(read_nibble(idx), dec_);
            loop_out = static_cast<float>(decoded) / 32768.0f;
            last_sample_ = loop_out;

            if (state_ == LooperState::Overdubbing && !reverse_ && !half_speed_) {
                const float mixed = clampf(loop_out + mono_in, -1.0f, 1.0f);
                const int16_t s16 = static_cast<int16_t>(mixed * 32767.0f);
                write_nibble(idx, encode_nibble(s16, overdub_enc_));
            }

            ++pos_samples_;
            if (pos_samples_ >= length_samples_) {
                pos_samples_ = 0;
            }
        }

        io.l[i] = sanitize_f32(io.l[i] + loop_out * level_);
        io.r[i] = sanitize_f32(io.r[i] + loop_out * level_);
    }
}

}  // namespace mr::dsp
