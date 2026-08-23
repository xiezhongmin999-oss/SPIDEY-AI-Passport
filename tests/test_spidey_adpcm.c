#include "spidey_adpcm.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define SAMPLES 320U

int main(void)
{
    int16_t source[SAMPLES];
    int16_t decoded[SAMPLES];
    uint8_t encoded[SAMPLES / 2U];
    spidey_adpcm_state_t encoder;
    spidey_adpcm_state_t decoder;
    int64_t error = 0;

    for (size_t index = 0; index < SAMPLES; ++index) {
        int value = ((int)(index % 64U) - 32) * 700;
        source[index] = (int16_t)value;
    }
    spidey_adpcm_init(&encoder);
    decoder = encoder;
    assert(spidey_adpcm_encode(source, SAMPLES, &encoder, encoded,
                               sizeof(encoded)) == sizeof(encoded));
    assert(spidey_adpcm_decode(encoded, sizeof(encoded), SAMPLES, &decoder,
                               decoded, SAMPLES) == SAMPLES);
    for (size_t index = 0; index < SAMPLES; ++index) {
        error += llabs((long long)source[index] - decoded[index]);
    }
    assert(error / SAMPLES < 2500);
    puts("spidey_adpcm tests passed");
    return 0;
}
