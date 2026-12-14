/*
 * MPI-Q circuit representation and builder.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_CIRCUIT_H
#define MPIQ_CIRCUIT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MPIQ_GATE_H = 0,
    MPIQ_GATE_X = 1,
    MPIQ_GATE_Y = 2,
    MPIQ_GATE_Z = 3,
    MPIQ_GATE_S = 4,
    MPIQ_GATE_T = 5,
    MPIQ_GATE_RX = 6,
    MPIQ_GATE_RY = 7,
    MPIQ_GATE_RZ = 8,
    MPIQ_GATE_CNOT = 9,
    MPIQ_GATE_CZ = 10,
    MPIQ_GATE_SWAP = 11,
    MPIQ_GATE_MEASURE = 12
} MPIQ_GateType;

typedef struct MPIQ_Circuit MPIQ_Circuit;

/* Create an empty circuit on n_qubits (1..64). */
MPIQ_Circuit *MPIQ_Circuit_create(uint32_t n_qubits);
void MPIQ_Circuit_free(MPIQ_Circuit *circuit);

/* Circuit metadata. */
uint32_t MPIQ_Circuit_n_qubits(const MPIQ_Circuit *circuit);
uint32_t MPIQ_Circuit_n_gates(const MPIQ_Circuit *circuit);
uint32_t MPIQ_Circuit_shots(const MPIQ_Circuit *circuit);
int MPIQ_Circuit_set_shots(MPIQ_Circuit *circuit, uint32_t shots);

/* Gate builders.  All return MPIQ_SUCCESS or a negative MPIQ_Error. */
int MPIQ_Circuit_h(MPIQ_Circuit *circuit, uint32_t qubit);
int MPIQ_Circuit_x(MPIQ_Circuit *circuit, uint32_t qubit);
int MPIQ_Circuit_y(MPIQ_Circuit *circuit, uint32_t qubit);
int MPIQ_Circuit_z(MPIQ_Circuit *circuit, uint32_t qubit);
int MPIQ_Circuit_s(MPIQ_Circuit *circuit, uint32_t qubit);
int MPIQ_Circuit_t(MPIQ_Circuit *circuit, uint32_t qubit);
int MPIQ_Circuit_rx(MPIQ_Circuit *circuit, uint32_t qubit, double theta);
int MPIQ_Circuit_ry(MPIQ_Circuit *circuit, uint32_t qubit, double theta);
int MPIQ_Circuit_rz(MPIQ_Circuit *circuit, uint32_t qubit, double theta);
int MPIQ_Circuit_cnot(MPIQ_Circuit *circuit, uint32_t control, uint32_t target);
int MPIQ_Circuit_cz(MPIQ_Circuit *circuit, uint32_t control, uint32_t target);
int MPIQ_Circuit_swap(MPIQ_Circuit *circuit, uint32_t a, uint32_t b);

/*
 * Add a measurement marker.  The built-in simulator treats measurement as a
 * terminal computational-basis sampling step; it does not implement
 * mid-circuit collapse or feedforward.
 */
int MPIQ_Circuit_measure(MPIQ_Circuit *circuit, uint32_t qubit);

/*
 * Add a Pauli observable term, e.g. coefficient 0.5 and pauli "ZZI".
 * The pauli string must contain exactly n_qubits characters from I/X/Y/Z.
 * Expectation values are computed by the simulator backend; the result
 * contains one expectation per term, in insertion order.
 */
int MPIQ_Circuit_add_pauli_term(MPIQ_Circuit *circuit, double coefficient,
                                const char *pauli);

uint32_t MPIQ_Circuit_n_pauli_terms(const MPIQ_Circuit *circuit);
int MPIQ_Circuit_pauli_term(const MPIQ_Circuit *circuit, uint32_t index,
                            double *coefficient, char *pauli,
                            size_t pauli_capacity);

/* Binary serialization.  The caller owns *buf and must free() it. */
int MPIQ_Circuit_serialize(const MPIQ_Circuit *circuit, void **buf,
                           size_t *len);
MPIQ_Circuit *MPIQ_Circuit_deserialize(const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_CIRCUIT_H */
