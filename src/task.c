/*
 * MPI-Q task and result objects.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "circuit_internal.h"

#include <stdlib.h>
#include <string.h>

#define MPIQ_MAX_EXPECTATIONS (1u << 20)
#define MPIQ_MAX_COUNTS (1u << 24)

/* ------------------------------------------------------------------------- */
/* Task                                                                      */
/* ------------------------------------------------------------------------- */

MPIQ_Task *MPIQ_Task_create_circuit(const MPIQ_Circuit *circuit,
                                    uint64_t task_id)
{
    MPIQ_Task *t;
    if (circuit == NULL) {
        mpiq_set_error(MPIQ_ERR_INVALID, "circuit is NULL");
        return NULL;
    }
    t = (MPIQ_Task *)calloc(1, sizeof(*t));
    if (t == NULL) {
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate task");
        return NULL;
    }
    t->circuit = mpiq_circuit_clone(circuit);
    if (t->circuit == NULL) {
        free(t);
        return NULL;
    }
    t->id = task_id;
    t->kind = MPIQ_TASK_CIRCUIT;
    return t;
}

MPIQ_Task *MPIQ_Task_create_waveform(const MPIQ_Waveform *waveform,
                                     uint64_t task_id)
{
    MPIQ_Task *t;
    if (waveform == NULL) {
        mpiq_set_error(MPIQ_ERR_INVALID, "waveform is NULL");
        return NULL;
    }
    t = (MPIQ_Task *)calloc(1, sizeof(*t));
    if (t == NULL) {
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate task");
        return NULL;
    }
    t->waveform = mpiq_waveform_clone(waveform);
    if (t->waveform == NULL) {
        free(t);
        return NULL;
    }
    t->id = task_id;
    t->kind = MPIQ_TASK_WAVEFORM;
    return t;
}

void MPIQ_Task_free(MPIQ_Task *task)
{
    if (task == NULL) {
        return;
    }
    MPIQ_Circuit_free(task->circuit);
    MPIQ_Waveform_free(task->waveform);
    free(task);
}

uint64_t MPIQ_Task_id(const MPIQ_Task *task)
{
    return task != NULL ? task->id : 0;
}

MPIQ_TaskKind MPIQ_Task_kind(const MPIQ_Task *task)
{
    return task != NULL ? task->kind : MPIQ_TASK_CIRCUIT;
}

const MPIQ_Circuit *MPIQ_Task_circuit(const MPIQ_Task *task)
{
    return task != NULL ? task->circuit : NULL;
}

const MPIQ_Waveform *MPIQ_Task_waveform(const MPIQ_Task *task)
{
    return task != NULL ? task->waveform : NULL;
}

int MPIQ_Task_serialize(const MPIQ_Task *task, void **buf, size_t *len)
{
    mpiq_buffer_t body;
    void *nested = NULL;
    size_t nested_len = 0;
    int rc;

    if (task == NULL || buf == NULL || len == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid task serialization");
    }
    *buf = NULL;
    *len = 0;
    if (task->kind == MPIQ_TASK_CIRCUIT) {
        rc = MPIQ_Circuit_serialize(task->circuit, &nested, &nested_len);
    } else if (task->kind == MPIQ_TASK_WAVEFORM) {
        rc = MPIQ_Waveform_serialize(task->waveform, &nested, &nested_len);
    } else {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid task kind");
    }
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    mpiq_buffer_init(&body);
    rc = mpiq_buffer_append_u64(&body, task->id);
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, (uint32_t)task->kind);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u64(&body, (uint64_t)nested_len);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append(&body, nested, nested_len);
    }
    free(nested);
    if (rc != MPIQ_SUCCESS) {
        mpiq_buffer_free(&body);
        return mpiq_set_error(rc, "cannot serialize task");
    }
    rc = mpiq_serialize_envelope(&body, MPIQ_MAGIC_TASK,
                                 MPIQ_SERIAL_VERSION, buf, len);
    mpiq_buffer_free(&body);
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(rc, "cannot build task envelope");
    }
    return MPIQ_SUCCESS;
}

MPIQ_Task *MPIQ_Task_deserialize(const void *buf, size_t len)
{
    const uint8_t *body;
    const uint8_t *p;
    const uint8_t *end;
    size_t body_len;
    uint64_t task_id;
    uint32_t kind;
    uint64_t nested_len;
    MPIQ_Task *task;
    int rc;

    rc = mpiq_deserialize_envelope(buf, len, MPIQ_MAGIC_TASK,
                                   MPIQ_SERIAL_VERSION, &body, &body_len);
    if (rc != MPIQ_SUCCESS) {
        mpiq_set_error(rc, "invalid task envelope");
        return NULL;
    }
    p = body;
    end = body + body_len;
    if ((size_t)(end - p) < 8 + 4 + 8) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "truncated task header");
        return NULL;
    }
    task_id = mpiq_get_u64(p);
    p += 8;
    kind = mpiq_get_u32(p);
    p += 4;
    nested_len = mpiq_get_u64(p);
    p += 8;
    if (nested_len > (uint64_t)(end - p)) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "truncated task payload");
        return NULL;
    }
    task = (MPIQ_Task *)calloc(1, sizeof(*task));
    if (task == NULL) {
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate task");
        return NULL;
    }
    task->id = task_id;
    if (kind == MPIQ_TASK_CIRCUIT) {
        task->kind = MPIQ_TASK_CIRCUIT;
        task->circuit = MPIQ_Circuit_deserialize(p, (size_t)nested_len);
        if (task->circuit == NULL) {
            free(task);
            return NULL;
        }
    } else if (kind == MPIQ_TASK_WAVEFORM) {
        task->kind = MPIQ_TASK_WAVEFORM;
        task->waveform = MPIQ_Waveform_deserialize(p, (size_t)nested_len);
        if (task->waveform == NULL) {
            free(task);
            return NULL;
        }
    } else {
        free(task);
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid task kind");
        return NULL;
    }
    p += (size_t)nested_len;
    if (p != end) {
        MPIQ_Task_free(task);
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "trailing task bytes");
        return NULL;
    }
    return task;
}

/* ------------------------------------------------------------------------- */
/* Result                                                                    */
/* ------------------------------------------------------------------------- */

MPIQ_Result *MPIQ_Result_create(uint64_t task_id, uint32_t n_qubits)
{
    MPIQ_Result *r;
    if (n_qubits == 0 || n_qubits > 64) {
        mpiq_set_error(MPIQ_ERR_INVALID, "result n_qubits must be in 1..64");
        return NULL;
    }
    r = (MPIQ_Result *)calloc(1, sizeof(*r));
    if (r == NULL) {
        mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate result");
        return NULL;
    }
    r->task_id = task_id;
    r->status = MPIQ_SUCCESS;
    r->n_qubits = n_qubits;
    return r;
}

void MPIQ_Result_free(MPIQ_Result *result)
{
    if (result == NULL) {
        return;
    }
    free(result->exp);
    free(result->counts);
    free(result);
}

uint64_t MPIQ_Result_task_id(const MPIQ_Result *r)
{
    return r != NULL ? r->task_id : 0;
}

int MPIQ_Result_status(const MPIQ_Result *r)
{
    return r != NULL ? r->status : MPIQ_ERR_INVALID;
}

int MPIQ_Result_set_status(MPIQ_Result *r, int status)
{
    if (r == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "result is NULL");
    }
    r->status = status;
    return MPIQ_SUCCESS;
}

uint32_t MPIQ_Result_n_qubits(const MPIQ_Result *r)
{
    return r != NULL ? r->n_qubits : 0;
}

uint64_t MPIQ_Result_n_shots(const MPIQ_Result *r)
{
    return r != NULL ? r->n_shots : 0;
}

void MPIQ_Result_set_n_shots(MPIQ_Result *r, uint64_t shots)
{
    if (r != NULL) {
        r->n_shots = shots;
    }
}

uint32_t MPIQ_Result_n_expectations(const MPIQ_Result *r)
{
    return r != NULL ? r->n_exp : 0;
}

int MPIQ_Result_add_expectation(MPIQ_Result *r, double value)
{
    if (r == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "result is NULL");
    }
    if (r->n_exp == MPIQ_MAX_EXPECTATIONS) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW, "too many expectations");
    }
    if (r->n_exp == r->exp_cap) {
        uint32_t cap = r->exp_cap == 0 ? 8 : r->exp_cap * 2;
        double *p;
        if (cap < r->exp_cap) {
            return mpiq_set_error(MPIQ_ERR_OVERFLOW,
                                  "expectation capacity overflow");
        }
        p = (double *)realloc(r->exp, (size_t)cap * sizeof(*p));
        if (p == NULL) {
            return mpiq_set_error(MPIQ_ERR_NOMEM,
                                  "cannot grow expectation array");
        }
        r->exp = p;
        r->exp_cap = cap;
    }
    r->exp[r->n_exp++] = value;
    return MPIQ_SUCCESS;
}

double MPIQ_Result_expectation(const MPIQ_Result *r, uint32_t index)
{
    if (r == NULL || index >= r->n_exp) {
        return 0.0;
    }
    return r->exp[index];
}

int MPIQ_Result_set_expectations(MPIQ_Result *r, const double *values,
                                 uint32_t n)
{
    if (r == NULL || (values == NULL && n > 0)) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid expectations");
    }
    if (n > MPIQ_MAX_EXPECTATIONS) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW, "too many expectations");
    }
    if (n > 0) {
        double *p = (double *)realloc(r->exp, (size_t)n * sizeof(*p));
        if (p == NULL) {
            return mpiq_set_error(MPIQ_ERR_NOMEM,
                                  "cannot allocate expectations");
        }
        r->exp = p;
        memcpy(r->exp, values, (size_t)n * sizeof(*p));
    } else {
        free(r->exp);
        r->exp = NULL;
    }
    r->n_exp = n;
    r->exp_cap = n;
    return MPIQ_SUCCESS;
}

uint32_t MPIQ_Result_n_counts(const MPIQ_Result *r)
{
    return r != NULL ? r->n_counts : 0;
}

int MPIQ_Result_add_count(MPIQ_Result *r, uint64_t bitstring, uint64_t count)
{
    if (r == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "result is NULL");
    }
    if (r->n_qubits < 64 && bitstring >= ((uint64_t)1 << r->n_qubits)) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "bitstring does not fit in %u qubits",
                              r->n_qubits);
    }
    if (r->n_counts == MPIQ_MAX_COUNTS) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW, "too many counts");
    }
    if (r->n_counts == r->counts_cap) {
        uint32_t cap = r->counts_cap == 0 ? 16 : r->counts_cap * 2;
        mpiq_count_t *p;
        if (cap < r->counts_cap) {
            return mpiq_set_error(MPIQ_ERR_OVERFLOW,
                                  "counts capacity overflow");
        }
        p = (mpiq_count_t *)realloc(r->counts, (size_t)cap * sizeof(*p));
        if (p == NULL) {
            return mpiq_set_error(MPIQ_ERR_NOMEM, "cannot grow counts array");
        }
        r->counts = p;
        r->counts_cap = cap;
    }
    r->counts[r->n_counts].bitstring = bitstring;
    r->counts[r->n_counts].count = count;
    r->n_counts++;
    return MPIQ_SUCCESS;
}

int MPIQ_Result_count(const MPIQ_Result *r, uint32_t index,
                      uint64_t *bitstring, uint64_t *count)
{
    if (r == NULL || index >= r->n_counts || bitstring == NULL ||
        count == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid count query");
    }
    *bitstring = r->counts[index].bitstring;
    *count = r->counts[index].count;
    return MPIQ_SUCCESS;
}

int MPIQ_Result_serialize(const MPIQ_Result *r, void **buf, size_t *len)
{
    mpiq_buffer_t body;
    uint32_t i;
    int rc;

    if (r == NULL || buf == NULL || len == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid result serialization");
    }
    *buf = NULL;
    *len = 0;
    mpiq_buffer_init(&body);
    rc = mpiq_buffer_append_u64(&body, r->task_id);
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, (uint32_t)r->status);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, r->n_qubits);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u64(&body, r->n_shots);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, r->n_exp);
    }
    for (i = 0; rc == MPIQ_SUCCESS && i < r->n_exp; i++) {
        rc = mpiq_buffer_append_f64(&body, r->exp[i]);
    }
    if (rc == MPIQ_SUCCESS) {
        rc = mpiq_buffer_append_u32(&body, r->n_counts);
    }
    for (i = 0; rc == MPIQ_SUCCESS && i < r->n_counts; i++) {
        rc = mpiq_buffer_append_u64(&body, r->counts[i].bitstring);
        if (rc == MPIQ_SUCCESS) {
            rc = mpiq_buffer_append_u64(&body, r->counts[i].count);
        }
    }
    if (rc != MPIQ_SUCCESS) {
        mpiq_buffer_free(&body);
        return mpiq_set_error(rc, "cannot serialize result");
    }
    rc = mpiq_serialize_envelope(&body, MPIQ_MAGIC_RESULT,
                                 MPIQ_SERIAL_VERSION, buf, len);
    mpiq_buffer_free(&body);
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(rc, "cannot build result envelope");
    }
    return MPIQ_SUCCESS;
}

MPIQ_Result *MPIQ_Result_deserialize(const void *buf, size_t len)
{
    const uint8_t *body;
    const uint8_t *p;
    const uint8_t *end;
    size_t body_len;
    uint64_t task_id;
    uint32_t status;
    uint32_t n_qubits;
    uint64_t n_shots;
    uint32_t n_exp;
    uint32_t n_counts;
    uint32_t i;
    MPIQ_Result *r;
    int rc;

    rc = mpiq_deserialize_envelope(buf, len, MPIQ_MAGIC_RESULT,
                                   MPIQ_SERIAL_VERSION, &body, &body_len);
    if (rc != MPIQ_SUCCESS) {
        mpiq_set_error(rc, "invalid result envelope");
        return NULL;
    }
    p = body;
    end = body + body_len;
    if ((size_t)(end - p) < 8 + 4 + 4 + 8 + 4 + 4) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "truncated result header");
        return NULL;
    }
    task_id = mpiq_get_u64(p);
    p += 8;
    status = mpiq_get_u32(p);
    p += 4;
    n_qubits = mpiq_get_u32(p);
    p += 4;
    n_shots = mpiq_get_u64(p);
    p += 8;
    n_exp = mpiq_get_u32(p);
    p += 4;
    if (n_exp > MPIQ_MAX_EXPECTATIONS ||
        (size_t)(end - p) < (size_t)n_exp * 8 + 4) {
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid expectation count");
        return NULL;
    }
    r = MPIQ_Result_create(task_id, n_qubits);
    if (r == NULL) {
        return NULL;
    }
    r->status = (int)status;
    r->n_shots = n_shots;
    for (i = 0; i < n_exp; i++) {
        double v = mpiq_bits_f64(mpiq_get_u64(p));
        p += 8;
        if (MPIQ_Result_add_expectation(r, v) != MPIQ_SUCCESS) {
            MPIQ_Result_free(r);
            return NULL;
        }
    }
    n_counts = mpiq_get_u32(p);
    p += 4;
    if (n_counts > MPIQ_MAX_COUNTS ||
        (size_t)(end - p) < (size_t)n_counts * 16) {
        MPIQ_Result_free(r);
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "invalid count count");
        return NULL;
    }
    for (i = 0; i < n_counts; i++) {
        uint64_t bits = mpiq_get_u64(p);
        uint64_t count = mpiq_get_u64(p + 8);
        p += 16;
        if (MPIQ_Result_add_count(r, bits, count) != MPIQ_SUCCESS) {
            MPIQ_Result_free(r);
            return NULL;
        }
    }
    if (p != end) {
        MPIQ_Result_free(r);
        mpiq_set_error(MPIQ_ERR_PROTOCOL, "trailing result bytes");
        return NULL;
    }
    return r;
}
