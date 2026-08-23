#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int16_t predictor;
    int8_t index;
} spidey_adpcm_state_t;

void spidey_adpcm_init(spidey_adpcm_state_t *state);

/* Encodes two 4-bit IMA ADPCM samples per byte, low nibble first. */
size_t spidey_adpcm_encode(const int16_t *pcm, size_t sample_count,
                           spidey_adpcm_state_t *state, uint8_t *encoded,
                           size_t encoded_capacity);

size_t spidey_adpcm_decode(const uint8_t *encoded, size_t encoded_size,
                           size_t sample_count, spidey_adpcm_state_t *state,
                           int16_t *pcm, size_t pcm_capacity);
