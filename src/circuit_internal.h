/*
 * Internal circuit, waveform, task, and result structures.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_CIRCUIT_INTERNAL_H
#define MPIQ_CIRCUIT_INTERNAL_H

#include "mpiq_internal.h"

#define MPIQ_MAGIC_CIRCUIT 0x4D434952u  /* "MCIR" */
#define MPIQ_MAGIC_WAVEFORM 0x4D574156u /* "MWAV" */
#define MPIQ_MAGIC_TASK 0x4D544153u     /* "MTAS" */
#define MPIQ_MAGIC_RESULT 0x4D524553u   /* "MRES" */
#define MPIQ_SERIAL_VERSION 1u

typedef struct {
    uint16_t type;
    uint16_t target;
    uint16_t control;
    uint16_t reserved;
    double param;
} mpiq_gate_t;

typedef struct {
    double coefficient;
    char *pauli;
} mpiq_pauli_term_t;

struct MPIQ_Circuit {
    uint32_t n_qubits;
    uint32_t n_gates;
    uint32_t gates_cap;
    uint32_t shots;
    mpiq_gate_t *gates;
    uint32_t n_pauli;
    uint32_t pauli_cap;
    mpiq_pauli_term_t *pauli;
};

struct MPIQ_Waveform {
    uint32_t device_id;
    uint32_t n_qubits;
    uint32_t n_channels;
    uint32_t n_samples;
    double sample_rate_hz;
    float *samples; /* n_channels * n_samples */
};

struct MPIQ_Task {
    uint64_t id;
    MPIQ_TaskKind kind;
    MPIQ_Circuit *circuit;
    MPIQ_Waveform *waveform;
};

typedef struct {
    uint64_t bitstring;
    uint64_t count;
} mpiq_count_t;

struct MPIQ_Result {
    uint64_t task_id;
    int status;
    uint32_t n_qubits;
    uint64_t n_shots;
    uint32_t n_exp;
    uint32_t exp_cap;
    double *exp;
    uint32_t n_counts;
    uint32_t counts_cap;
    mpiq_count_t *counts;
};

/* Deep-copy helpers used by task construction. */
MPIQ_Circuit *mpiq_circuit_clone(const MPIQ_Circuit *circuit);
MPIQ_Waveform *mpiq_waveform_clone(const MPIQ_Waveform *waveform);

/* Validate a circuit; returns MPIQ_SUCCESS or an error. */
int mpiq_circuit_validate(const MPIQ_Circuit *circuit, char *err,
                          size_t err_cap);

#endif /* MPIQ_CIRCUIT_INTERNAL_H */
