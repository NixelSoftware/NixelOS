#ifndef NIXEL_ES1370_H
#define NIXEL_ES1370_H

#include "../hal/audio.h"

/* Ensoniq AudioPCI ES1370: 16-bit stereo playback on DAC2, polled. */
int32_t es1370_probe(void);
extern const audio_driver_ops_t es1370_ops;

#endif
