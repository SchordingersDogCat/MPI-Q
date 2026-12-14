/*
 * MPI-Q serialization and utility helpers.
 *
 * Object serialization is communication-independent: task, circuit,
 * waveform, and result bytes are carried by MPI as opaque payloads.  The envelope validates
 * magic, format version, and body length; message integrity is provided by
 * the MPI implementation.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------------- */
/* Buffer                                                                    */
/* ------------------------------------------------------------------------- */

void mpiq_buffer_init(mpiq_buffer_t *b)
{
    if (b == NULL) {
        return;
    }
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void mpiq_buffer_free(mpiq_buffer_t *b)
{
    if (b == NULL) {
        return;
    }
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

int mpiq_buffer_reserve(mpiq_buffer_t *b, size_t extra)
{
    size_t need;
    size_t cap;
    uint8_t *p;

    if (b == NULL) {
        return MPIQ_ERR_INVALID;
    }
    if (extra > SIZE_MAX - b->len) {
        return MPIQ_ERR_OVERFLOW;
    }
    need = b->len + extra;
    if (need <= b->cap) {
        return MPIQ_SUCCESS;
    }
    cap = b->cap == 0 ? 128 : b->cap;
    while (cap < need) {
        if (cap > SIZE_MAX / 2) {
            cap = need;
            break;
        }
        cap *= 2;
    }
    p = (uint8_t *)realloc(b->data, cap);
    if (p == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    b->data = p;
    b->cap = cap;
    return MPIQ_SUCCESS;
}

int mpiq_buffer_append(mpiq_buffer_t *b, const void *data, size_t len)
{
    int rc;

    if (b == NULL || (data == NULL && len > 0)) {
        return MPIQ_ERR_INVALID;
    }
    rc = mpiq_buffer_reserve(b, len);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (len > 0) {
        memcpy(b->data + b->len, data, len);
    }
    b->len += len;
    return MPIQ_SUCCESS;
}

int mpiq_buffer_append_u8(mpiq_buffer_t *b, uint8_t v)
{
    return mpiq_buffer_append(b, &v, 1);
}

int mpiq_buffer_append_u16(mpiq_buffer_t *b, uint16_t v)
{
    uint8_t p[2];
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    return mpiq_buffer_append(b, p, sizeof(p));
}

int mpiq_buffer_append_u32(mpiq_buffer_t *b, uint32_t v)
{
    uint8_t p[4];
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
    return mpiq_buffer_append(b, p, sizeof(p));
}

int mpiq_buffer_append_u64(mpiq_buffer_t *b, uint64_t v)
{
    uint8_t p[8];
    int i;
    for (i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    }
    return mpiq_buffer_append(b, p, sizeof(p));
}

int mpiq_buffer_append_f64(mpiq_buffer_t *b, double v)
{
    return mpiq_buffer_append_u64(b, mpiq_f64_bits(v));
}

int mpiq_buffer_append_str(mpiq_buffer_t *b, const char *s)
{
    size_t len;
    int rc;

    if (s == NULL) {
        return mpiq_buffer_append_u32(b, 0);
    }
    len = strlen(s);
    if (len > UINT32_MAX) {
        return MPIQ_ERR_OVERFLOW;
    }
    rc = mpiq_buffer_append_u32(b, (uint32_t)len);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    return mpiq_buffer_append(b, s, len);
}

uint16_t mpiq_get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

uint32_t mpiq_get_u32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t mpiq_get_u64(const uint8_t *p)
{
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) {
        v = (v << 8) | (uint64_t)p[i];
    }
    return v;
}

void mpiq_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

void mpiq_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

void mpiq_put_u64(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    }
}

uint64_t mpiq_f64_bits(double v)
{
    uint64_t bits;
    memcpy(&bits, &v, sizeof(bits));
    return bits;
}

double mpiq_bits_f64(uint64_t bits)
{
    double v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

/* ------------------------------------------------------------------------- */
/* Envelope                                                                  */
/* ------------------------------------------------------------------------- */

#define MPIQ_ENVELOPE_HEADER 16u

int mpiq_serialize_envelope(mpiq_buffer_t *body, uint32_t magic,
                            uint32_t version, void **out, size_t *len)
{
    mpiq_buffer_t env;
    int rc;

    if (body == NULL || out == NULL || len == NULL) {
        return MPIQ_ERR_INVALID;
    }
    *out = NULL;
    *len = 0;
    mpiq_buffer_init(&env);
    rc = mpiq_buffer_append_u32(&env, magic);
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&env, version);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u64(&env, (uint64_t)body->len);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append(&env, body->data, body->len);
    }
    if (rc != MPIQ_SUCCESS) {
        mpiq_buffer_free(&env);
        return rc;
    }
    *out = env.data;
    *len = env.len;
    return MPIQ_SUCCESS;
}

int mpiq_deserialize_envelope(const void *buf, size_t len, uint32_t magic,
                              uint32_t version, const uint8_t **body,
                              size_t *body_len)
{
    const uint8_t *p = (const uint8_t *)buf;
    uint64_t blen;

    if (buf == NULL || body == NULL || body_len == NULL) {
        return MPIQ_ERR_INVALID;
    }
    if (len < MPIQ_ENVELOPE_HEADER) {
        return MPIQ_ERR_PROTOCOL;
    }
    if (mpiq_get_u32(p) != magic || mpiq_get_u32(p + 4) != version) {
        return MPIQ_ERR_PROTOCOL;
    }
    blen = mpiq_get_u64(p + 8);
    if (blen > SIZE_MAX || (size_t)blen != len - MPIQ_ENVELOPE_HEADER) {
        return MPIQ_ERR_PROTOCOL;
    }
    *body = p + MPIQ_ENVELOPE_HEADER;
    *body_len = (size_t)blen;
    return MPIQ_SUCCESS;
}

uint32_t mpiq_hash_bytes(const void *data, size_t len, uint32_t seed)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = seed == 0 ? 2166136261u : seed;
    size_t i;

    for (i = 0; i < len; i++) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

/* ------------------------------------------------------------------------- */
/* Time                                                                      */
/* ------------------------------------------------------------------------- */

int64_t mpiq_now_us(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)ts.tv_nsec / 1000LL;
}

void mpiq_sleep_us(uint64_t us)
{
    struct timespec req;
    struct timespec rem;

    req.tv_sec = (time_t)(us / 1000000u);
    req.tv_nsec = (long)((us % 1000000u) * 1000u);
    while (nanosleep(&req, &rem) != 0 && errno == EINTR) {
        req = rem;
    }
}
