/*
 * MPI-Q waveform builder and serialization.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "circuit_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MPIQ_MAX_WAVEFORM_SAMPLES ((size_t)1 << 27)

MPIQ_Waveform *MPIQ_Waveform_create(uint32_t device_id, uint32_t n_qubits,
                                    uint32_t n_channels, uint32_t n_samples,
                                    double sample_rate_hz)
{
    MPIQ_Waveform *w;
    size_t total;

    if (n_qubits == 0 || n_qubits > 64 || n_channels == 0 || n_samples == 0 ||
        !isfinite(sample_rate_hz) || sample_rate_hz <= 0.0) {
        mpiq_set_error(MPIQ_ERR_INVALID, "invalid waveform dimensions");
        return NULL;
    }
    if ((size_t)n_channels > MPIQ_MAX_WAVEFORM_SAMPLES / (size_t)n_samples) {
        mpiq_set_error(MPIQ_ERR_OVERFLOW, "waveform is too large");
        return NULL;
    }
    total = (size_t)n_channels * (size_t)n_samples;
    if (total > MPIQ_MAX_WAVEFORM_SAMPLES) {
        mpiq_set_error(MPIQ_ERR_OVERFLOW, "waveform is too large");
        return NULL;
    }
    w = (MPIQ_Waveform *)calloc(1, sizeof(*w));
    if (w == NULL) {
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate waveform");
        return NULL;
    }
    w->samples = (float *)calloc(total, sizeof(float));
    if (w->samples == NULL) {
        free(w);
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate waveform samples");
        return NULL;
    }
    w->device_id = device_id;
    w->n_qubits = n_qubits;
    w->n_channels = n_channels;
    w->n_samples = n_samples;
    w->sample_rate_hz = sample_rate_hz;
    return w;
}

void MPIQ_Waveform_free(MPIQ_Waveform *waveform)
{
    if (waveform == NULL) {
        return;
    }
    free(waveform->samples);
    free(waveform);
}

uint32_t MPIQ_Waveform_device_id(const MPIQ_Waveform *w)
{
    return w != NULL ? w->device_id : 0;
}
uint32_t MPIQ_Waveform_n_qubits(const MPIQ_Waveform *w)
{
    return w != NULL ? w->n_qubits : 0;
}
uint32_t MPIQ_Waveform_n_channels(const MPIQ_Waveform *w)
{
    return w != NULL ? w->n_channels : 0;
}
uint32_t MPIQ_Waveform_n_samples(const MPIQ_Waveform *w)
{
    return w != NULL ? w->n_samples : 0;
}
double MPIQ_Waveform_sample_rate(const MPIQ_Waveform *w)
{
    return w != NULL ? w->sample_rate_hz : 0.0;
}

int MPIQ_Waveform_set(MPIQ_Waveform *w, uint32_t channel, uint32_t sample,
                      float value)
{
    if (w == NULL || channel >= w->n_channels || sample >= w->n_samples) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "waveform index out of range");
    }
    w->samples[(size_t)channel * w->n_samples + sample] = value;
    return MPIQ_SUCCESS;
}

int MPIQ_Waveform_get(const MPIQ_Waveform *w, uint32_t channel,
                      uint32_t sample, float *value)
{
    if (w == NULL || value == NULL || channel >= w->n_channels ||
        sample >= w->n_samples) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "waveform index out of range");
    }
    *value = w->samples[(size_t)channel * w->n_samples + sample];
    return MPIQ_SUCCESS;
}

float *MPIQ_Waveform_data(MPIQ_Waveform *w)
{
    return w != NULL ? w->samples : NULL;
}

const float *MPIQ_Waveform_const_data(const MPIQ_Waveform *w)
{
    return w != NULL ? w->samples : NULL;
}

size_t MPIQ_Waveform_payload_bytes(const MPIQ_Waveform *w)
{
    if (w == NULL) {
        return 0;
    }
    return (size_t)w->n_channels * (size_t)w->n_samples * sizeof(float);
}

MPIQ_Waveform *mpiq_waveform_clone(const MPIQ_Waveform *src)
{
    MPIQ_Waveform *dst;
    if (src == NULL) {
        return NULL;
    }
    dst = MPIQ_Waveform_create(src->device_id, src->n_qubits, src->n_channels,
                               src->n_samples, src->sample_rate_hz);
    if (dst == NULL) {
        return NULL;
    }
    memcpy(dst->samples, src->samples, MPIQ_Waveform_payload_bytes(src));
    return dst;
}

int MPIQ_Waveform_serialize(const MPIQ_Waveform *w, void **buf, size_t *len)
{
    mpiq_buffer_t body;
    size_t total;
    size_t i;
    int rc;

    if (w == NULL || buf == NULL || len == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid waveform serialization");
    }
    *buf = NULL;
    *len = 0;
    total = (size_t)w->n_channels * (size_t)w->n_samples;
    if (total > MPIQ_MAX_WAVEFORM_SAMPLES) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW, "waveform is too large");
    }
    mpiq_buffer_init(&body);
    rc = mpiq_buffer_append_u32(&body, w->device_id);
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, w->n_qubits);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, w->n_channels);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, w->n_samples);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_f64(&body, w->sample_rate_hz);
    }
    for (i = 0; rc == MPIQ_SUCCESS && i < total; i++) {
        uint32_t bits;
        memcpy(&bits, &w->samples[i], sizeof(bits));
        rc = mpiq_buffer_append_u32(&body, bits);
    }
    if (rc != MPIQ_SUCCESS) {
        mpiq_buffer_free(&body);
        return mpiq_set_error(rc, "cannot serialize waveform");
    }
    rc = mpiq_serialize_envelope(&body, MPIQ_MAGIC_WAVEFORM,
                                 MPIQ_SERIAL_VERSION, buf, len);
    mpiq_buffer_free(&body);
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(rc, "cannot build waveform envelope");
    }
    return MPIQ_SUCCESS;
}

static int wf_read_u32(const uint8_t **p, const uint8_t *end, uint32_t *v)
{
    if ((size_t)(end - *p) < 4) {
        return MPIQ_ERR_PROTOCOL;
    }
    *v = mpiq_get_u32(*p);
    *p += 4;
    return MPIQ_SUCCESS;
}

MPIQ_Waveform *MPIQ_Waveform_deserialize(const void *buf, size_t len)
{
    const uint8_t *body;
    const uint8_t *p;
    const uint8_t *end;
    size_t body_len;
    uint32_t device_id;
    uint32_t n_qubits;
    uint32_t n_channels;
    uint32_t n_samples;
    uint64_t sr_bits;
    double sample_rate;
    MPIQ_Waveform *w;
    size_t total;
    size_t i;
    int rc;

    rc = mpiq_deserialize_envelope(buf, len, MPIQ_MAGIC_WAVEFORM,
                                   MPIQ_SERIAL_VERSION, &body, &body_len);
    if (rc != MPIQ_SUCCESS) {
        mpiq_set_error(rc, "invalid waveform envelope");
        return NULL;
    }
    p = body;
    end = body + body_len;
    rc = wf_read_u32(&p, end, &device_id);
    if (rc == MPIQ_SUCCESS) {
        rc = wf_read_u32(&p, end, &n_qubits);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = wf_read_u32(&p, end, &n_channels);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = wf_read_u32(&p, end, &n_samples);
    }
    if (rc != MPIQ_SUCCESS || (size_t)(end - p) < 8) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid waveform header");
        return NULL;
    }
    sr_bits = mpiq_get_u64(p);
    p += 8;
    sample_rate = mpiq_bits_f64(sr_bits);
    if (n_qubits == 0 || n_qubits > 64 || n_channels == 0 ||
        n_samples == 0 || !isfinite(sample_rate) || sample_rate <= 0.0) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid waveform dimensions");
        return NULL;
    }
    if ((size_t)n_channels > MPIQ_MAX_WAVEFORM_SAMPLES / (size_t)n_samples) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "waveform is too large");
        return NULL;
    }
    total = (size_t)n_channels * (size_t)n_samples;
    if (total > MPIQ_MAX_WAVEFORM_SAMPLES ||
        (size_t)(end - p) != total * 4) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid waveform payload size");
        return NULL;
    }
    w = MPIQ_Waveform_create(device_id, n_qubits, n_channels, n_samples,
                             sample_rate);
    if (w == NULL) {
        return NULL;
    }
    for (i = 0; i < total; i++) {
        uint32_t bits = mpiq_get_u32(p);
        memcpy(&w->samples[i], &bits, sizeof(bits));
        p += 4;
    }
    return w;
}
