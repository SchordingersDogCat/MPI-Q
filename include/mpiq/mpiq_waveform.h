/*
 * MPI-Q waveform payload.
 *
 * A waveform is the device-native representation of a control operation:
 * one block of samples per channel.  The mock-device backend and physical
 * device adapters can consume this format.  The simulation backend normally
 * consumes MPIQ_Circuit payloads instead.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_WAVEFORM_H
#define MPIQ_WAVEFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MPIQ_Waveform MPIQ_Waveform;

MPIQ_Waveform *MPIQ_Waveform_create(uint32_t device_id, uint32_t n_qubits,
                                    uint32_t n_channels, uint32_t n_samples,
                                    double sample_rate_hz);
void MPIQ_Waveform_free(MPIQ_Waveform *waveform);

uint32_t MPIQ_Waveform_device_id(const MPIQ_Waveform *waveform);
uint32_t MPIQ_Waveform_n_qubits(const MPIQ_Waveform *waveform);
uint32_t MPIQ_Waveform_n_channels(const MPIQ_Waveform *waveform);
uint32_t MPIQ_Waveform_n_samples(const MPIQ_Waveform *waveform);
double MPIQ_Waveform_sample_rate(const MPIQ_Waveform *waveform);

/* Set/get one sample.  Samples are stored channel-major. */
int MPIQ_Waveform_set(MPIQ_Waveform *waveform, uint32_t channel,
                      uint32_t sample, float value);
int MPIQ_Waveform_get(const MPIQ_Waveform *waveform, uint32_t channel,
                      uint32_t sample, float *value);
float *MPIQ_Waveform_data(MPIQ_Waveform *waveform);
const float *MPIQ_Waveform_const_data(const MPIQ_Waveform *waveform);

/* Total payload bytes (channels * samples * sizeof(float)). */
size_t MPIQ_Waveform_payload_bytes(const MPIQ_Waveform *waveform);

int MPIQ_Waveform_serialize(const MPIQ_Waveform *waveform, void **buf,
                            size_t *len);
MPIQ_Waveform *MPIQ_Waveform_deserialize(const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_WAVEFORM_H */
