/*
 * MPI-Q circuit builder and serialization.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "circuit_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MPIQ_MAX_QUBITS 64u
#define MPIQ_MAX_GATES (1u << 24)
#define MPIQ_MAX_PAULI (1u << 16)

/* ------------------------------------------------------------------------- */
/* Creation and validation                                                   */
/* ------------------------------------------------------------------------- */

MPIQ_Circuit *MPIQ_Circuit_create(uint32_t n_qubits)
{
    MPIQ_Circuit *c;

    if (n_qubits == 0 || n_qubits > MPIQ_MAX_QUBITS) {
        mpiq_set_error(MPIQ_ERR_INVALID, "n_qubits must be in 1..%u",
                       MPIQ_MAX_QUBITS);
        return NULL;
    }
    c = (MPIQ_Circuit *)calloc(1, sizeof(*c));
    if (c == NULL) {
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate circuit");
        return NULL;
    }
    c->n_qubits = n_qubits;
    return c;
}

void MPIQ_Circuit_free(MPIQ_Circuit *circuit)
{
    uint32_t i;
    if (circuit == NULL) {
        return;
    }
    free(circuit->gates);
    if (circuit->pauli != NULL) {
        for (i = 0; i < circuit->n_pauli; i++) {
            free(circuit->pauli[i].pauli);
        }
        free(circuit->pauli);
    }
    free(circuit);
}

uint32_t MPIQ_Circuit_n_qubits(const MPIQ_Circuit *circuit)
{
    return circuit != NULL ? circuit->n_qubits : 0;
}

uint32_t MPIQ_Circuit_n_gates(const MPIQ_Circuit *circuit)
{
    return circuit != NULL ? circuit->n_gates : 0;
}

uint32_t MPIQ_Circuit_shots(const MPIQ_Circuit *circuit)
{
    return circuit != NULL ? circuit->shots : 0;
}

int MPIQ_Circuit_set_shots(MPIQ_Circuit *circuit, uint32_t shots)
{
    if (circuit == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "circuit is NULL");
    }
    circuit->shots = shots;
    return MPIQ_SUCCESS;
}

static int add_gate(MPIQ_Circuit *c, uint16_t type, uint16_t target,
                    uint16_t control, double param)
{
    if (c == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "circuit is NULL");
    }
    if (target >= c->n_qubits) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "gate target index out of range");
    }
    if (type == MPIQ_GATE_CNOT || type == MPIQ_GATE_CZ ||
        type == MPIQ_GATE_SWAP) {
        if (control >= c->n_qubits) {
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "gate control index out of range");
        }
    }
    if ((type == MPIQ_GATE_CNOT || type == MPIQ_GATE_CZ) &&
        target == control) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "two-qubit gate needs distinct qubits");
    }
    if (type == MPIQ_GATE_SWAP && target == control) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "SWAP needs distinct qubits");
    }
    if ((type == MPIQ_GATE_RX || type == MPIQ_GATE_RY ||
         type == MPIQ_GATE_RZ) && !isfinite(param)) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "gate parameter is not finite");
    }
    if (c->n_gates == MPIQ_MAX_GATES) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW, "too many gates");
    }
    if (c->n_gates == c->gates_cap) {
        uint32_t cap = c->gates_cap == 0 ? 32 : c->gates_cap * 2;
        mpiq_gate_t *p;
        if (cap < c->gates_cap) {
            return mpiq_set_error(MPIQ_ERR_OVERFLOW, "gate capacity overflow");
        }
        p = (mpiq_gate_t *)realloc(c->gates,
                                   (size_t)cap * sizeof(*p));
        if (p == NULL) {
            return mpiq_set_error(MPIQ_ERR_NOMEM, "cannot grow gate array");
        }
        c->gates = p;
        c->gates_cap = cap;
    }
    c->gates[c->n_gates].type = type;
    c->gates[c->n_gates].target = target;
    c->gates[c->n_gates].control = control;
    c->gates[c->n_gates].reserved = 0;
    c->gates[c->n_gates].param = param;
    c->n_gates++;
    return MPIQ_SUCCESS;
}

int MPIQ_Circuit_h(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_H, (uint16_t)q, 0, 0.0);
}
int MPIQ_Circuit_x(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_X, (uint16_t)q, 0, 0.0);
}
int MPIQ_Circuit_y(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_Y, (uint16_t)q, 0, 0.0);
}
int MPIQ_Circuit_z(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_Z, (uint16_t)q, 0, 0.0);
}
int MPIQ_Circuit_s(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_S, (uint16_t)q, 0, 0.0);
}
int MPIQ_Circuit_t(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_T, (uint16_t)q, 0, 0.0);
}
int MPIQ_Circuit_rx(MPIQ_Circuit *c, uint32_t q, double theta)
{
    return add_gate(c, MPIQ_GATE_RX, (uint16_t)q, 0, theta);
}
int MPIQ_Circuit_ry(MPIQ_Circuit *c, uint32_t q, double theta)
{
    return add_gate(c, MPIQ_GATE_RY, (uint16_t)q, 0, theta);
}
int MPIQ_Circuit_rz(MPIQ_Circuit *c, uint32_t q, double theta)
{
    return add_gate(c, MPIQ_GATE_RZ, (uint16_t)q, 0, theta);
}
int MPIQ_Circuit_cnot(MPIQ_Circuit *c, uint32_t control, uint32_t target)
{
    return add_gate(c, MPIQ_GATE_CNOT, (uint16_t)target,
                    (uint16_t)control, 0.0);
}
int MPIQ_Circuit_cz(MPIQ_Circuit *c, uint32_t control, uint32_t target)
{
    return add_gate(c, MPIQ_GATE_CZ, (uint16_t)target, (uint16_t)control, 0.0);
}
int MPIQ_Circuit_swap(MPIQ_Circuit *c, uint32_t a, uint32_t b)
{
    return add_gate(c, MPIQ_GATE_SWAP, (uint16_t)a, (uint16_t)b, 0.0);
}
int MPIQ_Circuit_measure(MPIQ_Circuit *c, uint32_t q)
{
    return add_gate(c, MPIQ_GATE_MEASURE, (uint16_t)q, 0, 0.0);
}

int MPIQ_Circuit_add_pauli_term(MPIQ_Circuit *c, double coefficient,
                                const char *pauli)
{
    size_t len;
    char *copy;

    if (c == NULL || pauli == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid Pauli term");
    }
    len = strlen(pauli);
    if (len != c->n_qubits) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "Pauli string length %zu != n_qubits %u", len,
                              c->n_qubits);
    }
    if (!isfinite(coefficient)) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "Pauli coefficient is not finite");
    }
    for (size_t i = 0; i < len; i++) {
        char ch = pauli[i];
        if (ch != 'I' && ch != 'X' && ch != 'Y' && ch != 'Z') {
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "Pauli string must contain only I/X/Y/Z");
        }
    }
    if (c->n_pauli == MPIQ_MAX_PAULI) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW, "too many Pauli terms");
    }
    copy = (char *)malloc(len + 1);
    if (copy == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate Pauli string");
    }
    memcpy(copy, pauli, len + 1);
    if (c->n_pauli == c->pauli_cap) {
        uint32_t cap = c->pauli_cap == 0 ? 8 : c->pauli_cap * 2;
        mpiq_pauli_term_t *p;
        if (cap < c->pauli_cap) {
            free(copy);
            return mpiq_set_error(MPIQ_ERR_OVERFLOW,
                                  "Pauli capacity overflow");
        }
        p = (mpiq_pauli_term_t *)realloc(
            c->pauli, (size_t)cap * sizeof(*p));
        if (p == NULL) {
            free(copy);
            return mpiq_set_error(MPIQ_ERR_NOMEM,
                                  "cannot grow Pauli array");
        }
        c->pauli = p;
        c->pauli_cap = cap;
    }
    c->pauli[c->n_pauli].coefficient = coefficient;
    c->pauli[c->n_pauli].pauli = copy;
    c->n_pauli++;
    return MPIQ_SUCCESS;
}

uint32_t MPIQ_Circuit_n_pauli_terms(const MPIQ_Circuit *circuit)
{
    return circuit != NULL ? circuit->n_pauli : 0;
}

int MPIQ_Circuit_pauli_term(const MPIQ_Circuit *circuit, uint32_t index,
                            double *coefficient, char *pauli,
                            size_t pauli_capacity)
{
    size_t len;
    if (circuit == NULL || index >= circuit->n_pauli || coefficient == NULL ||
        pauli == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid Pauli term query");
    }
    len = strlen(circuit->pauli[index].pauli);
    if (pauli_capacity < len + 1) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW,
                              "Pauli output buffer too small");
    }
    *coefficient = circuit->pauli[index].coefficient;
    memcpy(pauli, circuit->pauli[index].pauli, len + 1);
    return MPIQ_SUCCESS;
}

int mpiq_circuit_validate(const MPIQ_Circuit *c, char *err, size_t err_cap)
{
    uint32_t i;
    if (c == NULL) {
        if (err != NULL) {
            (void)snprintf(err, err_cap, "circuit is NULL");
        }
        return MPIQ_ERR_INVALID;
    }
    if (c->n_qubits == 0 || c->n_qubits > MPIQ_MAX_QUBITS) {
        if (err != NULL) {
            (void)snprintf(err, err_cap, "invalid n_qubits %u",
                           c->n_qubits);
        }
        return MPIQ_ERR_INVALID;
    }
    if (c->n_gates > MPIQ_MAX_GATES || c->n_pauli > MPIQ_MAX_PAULI) {
        if (err != NULL) {
            (void)snprintf(err, err_cap, "circuit exceeds size limits");
        }
        return MPIQ_ERR_OVERFLOW;
    }
    for (i = 0; i < c->n_gates; i++) {
        const mpiq_gate_t *g = &c->gates[i];
        if (g->type > MPIQ_GATE_MEASURE) {
            if (err != NULL) {
                (void)snprintf(err, err_cap, "invalid gate type %u",
                               g->type);
            }
            return MPIQ_ERR_INVALID;
        }
        if (g->target >= c->n_qubits) {
            if (err != NULL) {
                (void)snprintf(err, err_cap,
                               "gate %u target out of range", i);
            }
            return MPIQ_ERR_INVALID;
        }
        if (g->type == MPIQ_GATE_CNOT || g->type == MPIQ_GATE_CZ ||
            g->type == MPIQ_GATE_SWAP) {
            if (g->control >= c->n_qubits) {
                if (err != NULL) {
                    (void)snprintf(err, err_cap,
                                   "gate %u control out of range", i);
                }
                return MPIQ_ERR_INVALID;
            }
            if ((g->type == MPIQ_GATE_CNOT || g->type == MPIQ_GATE_CZ ||
                 g->type == MPIQ_GATE_SWAP) &&
                g->control == g->target) {
                if (err != NULL) {
                    (void)snprintf(err, err_cap,
                                   "gate %u has identical qubits", i);
                }
                return MPIQ_ERR_INVALID;
            }
        }
        if ((g->type == MPIQ_GATE_RX || g->type == MPIQ_GATE_RY ||
             g->type == MPIQ_GATE_RZ) && !isfinite(g->param)) {
            if (err != NULL) {
                (void)snprintf(err, err_cap,
                               "gate %u has non-finite parameter", i);
            }
            return MPIQ_ERR_INVALID;
        }
    }
    for (i = 0; i < c->n_pauli; i++) {
        const char *p = c->pauli[i].pauli;
        size_t j;
        if (p == NULL || strlen(p) != c->n_qubits ||
            !isfinite(c->pauli[i].coefficient)) {
            if (err != NULL) {
                (void)snprintf(err, err_cap, "invalid Pauli term %u", i);
            }
            return MPIQ_ERR_INVALID;
        }
        for (j = 0; j < c->n_qubits; j++) {
            if (p[j] != 'I' && p[j] != 'X' && p[j] != 'Y' && p[j] != 'Z') {
                if (err != NULL) {
                    (void)snprintf(err, err_cap,
                                   "invalid Pauli character in term %u", i);
                }
                return MPIQ_ERR_INVALID;
            }
        }
    }
    return MPIQ_SUCCESS;
}

MPIQ_Circuit *mpiq_circuit_clone(const MPIQ_Circuit *src)
{
    MPIQ_Circuit *dst;
    uint32_t i;

    if (src == NULL) {
        return NULL;
    }
    dst = MPIQ_Circuit_create(src->n_qubits);
    if (dst == NULL) {
        return NULL;
    }
    dst->shots = src->shots;
    for (i = 0; i < src->n_gates; i++) {
        const mpiq_gate_t *g = &src->gates[i];
        if (add_gate(dst, g->type, g->target, g->control, g->param) !=
            MPIQ_SUCCESS) {
            MPIQ_Circuit_free(dst);
            return NULL;
        }
    }
    for (i = 0; i < src->n_pauli; i++) {
        if (MPIQ_Circuit_add_pauli_term(dst, src->pauli[i].coefficient,
                                       src->pauli[i].pauli) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(dst);
            return NULL;
        }
    }
    return dst;
}

/* ------------------------------------------------------------------------- */
/* Serialization                                                             */
/* ------------------------------------------------------------------------- */

int MPIQ_Circuit_serialize(const MPIQ_Circuit *c, void **buf, size_t *len)
{
    mpiq_buffer_t body;
    uint32_t i;
    int rc;
    char err[128];

    if (buf == NULL || len == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid serialize output");
    }
    *buf = NULL;
    *len = 0;
    rc = mpiq_circuit_validate(c, err, sizeof(err));
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(rc, "invalid circuit: %s", err);
    }
    mpiq_buffer_init(&body);
    rc = mpiq_buffer_append_u32(&body, c->n_qubits);
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, c->shots);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, c->n_gates);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, c->n_pauli);
    }
    for (i = 0; rc == MPIQ_SUCCESS && i < c->n_gates; i++) {
        const mpiq_gate_t *g = &c->gates[i];
        rc = mpiq_buffer_append_u16(&body, g->type);
        if (rc == MPIQ_SUCCESS) {
            rc = mpiq_buffer_append_u16(&body, g->target);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = mpiq_buffer_append_u16(&body, g->control);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = mpiq_buffer_append_u16(&body, g->reserved);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = mpiq_buffer_append_f64(&body, g->param);
        }
    }
    for (i = 0; rc == MPIQ_SUCCESS && i < c->n_pauli; i++) {
        const mpiq_pauli_term_t *p = &c->pauli[i];
        rc = mpiq_buffer_append_f64(&body, p->coefficient);
        if (rc == MPIQ_SUCCESS) {
            rc = mpiq_buffer_append_str(&body, p->pauli);
        }
    }
    if (rc != MPIQ_SUCCESS) {
        mpiq_buffer_free(&body);
        return mpiq_set_error(rc, "cannot build circuit serialization");
    }
    rc = mpiq_serialize_envelope(&body, MPIQ_MAGIC_CIRCUIT,
                                 MPIQ_SERIAL_VERSION, buf, len);
    mpiq_buffer_free(&body);
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(rc, "cannot serialize circuit");
    }
    return MPIQ_SUCCESS;
}

static int read_u16(const uint8_t **p, const uint8_t *end, uint16_t *v)
{
    if ((size_t)(end - *p) < 2) {
        return MPIQ_ERR_PROTOCOL;
    }
    *v = mpiq_get_u16(*p);
    *p += 2;
    return MPIQ_SUCCESS;
}

static int read_u32(const uint8_t **p, const uint8_t *end, uint32_t *v)
{
    if ((size_t)(end - *p) < 4) {
        return MPIQ_ERR_PROTOCOL;
    }
    *v = mpiq_get_u32(*p);
    *p += 4;
    return MPIQ_SUCCESS;
}

static int read_u64(const uint8_t **p, const uint8_t *end, uint64_t *v)
{
    if ((size_t)(end - *p) < 8) {
        return MPIQ_ERR_PROTOCOL;
    }
    *v = mpiq_get_u64(*p);
    *p += 8;
    return MPIQ_SUCCESS;
}

static int read_f64(const uint8_t **p, const uint8_t *end, double *v)
{
    uint64_t bits;
    int rc = read_u64(p, end, &bits);
    if (rc == MPIQ_SUCCESS) {
        *v = mpiq_bits_f64(bits);
    }
    return rc;
}

static int read_str(const uint8_t **p, const uint8_t *end, char **out)
{
    uint32_t len;
    char *s;
    int rc = read_u32(p, end, &len);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (len > (size_t)(end - *p)) {
        return MPIQ_ERR_PROTOCOL;
    }
    s = (char *)malloc((size_t)len + 1);
    if (s == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    memcpy(s, *p, len);
    s[len] = '\0';
    *p += len;
    *out = s;
    return MPIQ_SUCCESS;
}

MPIQ_Circuit *MPIQ_Circuit_deserialize(const void *buf, size_t len)
{
    const uint8_t *body;
    const uint8_t *p;
    const uint8_t *end;
    size_t body_len;
    uint32_t n_qubits;
    uint32_t shots;
    uint32_t n_gates;
    uint32_t n_pauli;
    uint32_t i;
    MPIQ_Circuit *c;
    int rc;

    rc = mpiq_deserialize_envelope(buf, len, MPIQ_MAGIC_CIRCUIT,
                                   MPIQ_SERIAL_VERSION, &body, &body_len);
    if (rc != MPIQ_SUCCESS) {
        mpiq_set_error(rc, "invalid circuit envelope");
        return NULL;
    }
    p = body;
    end = body + body_len;
    rc = read_u32(&p, end, &n_qubits);
    if (rc == MPIQ_SUCCESS) {
        rc = read_u32(&p, end, &shots);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = read_u32(&p, end, &n_gates);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = read_u32(&p, end, &n_pauli);
    }
    if (rc != MPIQ_SUCCESS || n_gates > MPIQ_MAX_GATES ||
        n_pauli > MPIQ_MAX_PAULI) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid circuit header");
        return NULL;
    }
    c = MPIQ_Circuit_create(n_qubits);
    if (c == NULL) {
        return NULL;
    }
    c->shots = shots;
    for (i = 0; i < n_gates; i++) {
        uint16_t type;
        uint16_t target;
        uint16_t control;
        uint16_t reserved;
        double param;
        rc = read_u16(&p, end, &type);
        if (rc == MPIQ_SUCCESS) {
            rc = read_u16(&p, end, &target);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = read_u16(&p, end, &control);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = read_u16(&p, end, &reserved);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = read_f64(&p, end, &param);
        }
        (void)reserved;
        if (rc == MPIQ_SUCCESS) {
            rc = add_gate(c, type, target, control, param);
        }
        if (rc != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid gate record");
            return NULL;
        }
    }
    for (i = 0; i < n_pauli; i++) {
        double coeff;
        char *pauli = NULL;
        rc = read_f64(&p, end, &coeff);
        if (rc == MPIQ_SUCCESS) {
            rc = read_str(&p, end, &pauli);
        }
        if (rc == MPIQ_SUCCESS) {
            rc = MPIQ_Circuit_add_pauli_term(c, coeff, pauli);
        }
        free(pauli);
        if (rc != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid Pauli record");
            return NULL;
        }
    }
    if (p != end) {
        MPIQ_Circuit_free(c);
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "trailing circuit bytes");
        return NULL;
    }
    return c;
}
