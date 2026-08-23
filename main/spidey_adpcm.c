#include "spidey_adpcm.h"

#include <limits.h>

static const int16_t STEP_TABLE[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
    143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
    494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
    4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767,
};

static const int8_t INDEX_TABLE[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
};

static int clamp_int(int value, int lower, int upper)
{
    if (value < lower) return lower;
    if (value > upper) return upper;
    return value;
}

static uint8_t encode_sample(int16_t sample, spidey_adpcm_state_t *state)
{
    int predictor = state->predictor;
    int step = STEP_TABLE[(int)state->index];
    int difference = (int)sample - predictor;
    int delta = step >> 3;
    uint8_t code = 0;

    if (difference < 0) {
        code = 8;
        difference = -difference;
    }
    if (difference >= step) {
        code |= 4;
        difference -= step;
        delta += step;
    }
    step >>= 1;
    if (difference >= step) {
        code |= 2;
        difference -= step;
        delta += step;
    }
    step >>= 1;
    if (difference >= step) {
        code |= 1;
        delta += step;
    }

    predictor += (code & 8U) ? -delta : delta;
    predictor = clamp_int(predictor, INT16_MIN, INT16_MAX);
    state->predictor = (int16_t)predictor;
    state->index = (int8_t)clamp_int(
        (int)state->index + INDEX_TABLE[code], 0, 88);
    return code;
}

static int16_t decode_sample(uint8_t code, spidey_adpcm_state_t *state)
{
    int step = STEP_TABLE[(int)state->index];
    int delta = step >> 3;
    int predictor;

    if (code & 4U) delta += step;
    if (code & 2U) delta += step >> 1;
    if (code & 1U) delta += step >> 2;
    predictor = (int)state->predictor + ((code & 8U) ? -delta : delta);
    predictor = clamp_int(predictor, INT16_MIN, INT16_MAX);
    state->predictor = (int16_t)predictor;
    state->index = (int8_t)clamp_int(
        (int)state->index + INDEX_TABLE[code & 0x0FU], 0, 88);
    return state->predictor;
}

void spidey_adpcm_init(spidey_adpcm_state_t *state)
{
    if (state == NULL) return;
    state->predictor = 0;
    state->index = 0;
}

size_t spidey_adpcm_encode(const int16_t *pcm, size_t sample_count,
                           spidey_adpcm_state_t *state, uint8_t *encoded,
                           size_t encoded_capacity)
{
    size_t required = (sample_count + 1U) / 2U;

    if (pcm == NULL || state == NULL || encoded == NULL ||
        encoded_capacity < required) {
        return 0;
    }
    for (size_t index = 0; index < sample_count; ++index) {
        uint8_t code = encode_sample(pcm[index], state);
        if ((index & 1U) == 0U) {
            encoded[index / 2U] = code;
        } else {
            encoded[index / 2U] |= (uint8_t)(code << 4);
        }
    }
    return required;
}

size_t spidey_adpcm_decode(const uint8_t *encoded, size_t encoded_size,
                           size_t sample_count, spidey_adpcm_state_t *state,
                           int16_t *pcm, size_t pcm_capacity)
{
    if (encoded == NULL || state == NULL || pcm == NULL ||
        encoded_size < (sample_count + 1U) / 2U || pcm_capacity < sample_count) {
        return 0;
    }
    for (size_t index = 0; index < sample_count; ++index) {
        uint8_t byte = encoded[index / 2U];
        uint8_t code = (index & 1U) == 0U ? (byte & 0x0FU) : (byte >> 4);
        pcm[index] = decode_sample(code, state);
    }
    return sample_count;
}
