/*
 * MPI-Q task and result objects.
 *
 * A task is the unit of work sent from a classical controller to a quantum
 * worker.  It carries either a circuit (portable mode) or a waveform
 * (device-native mode).  A result carries measurement counts and/or Pauli
 * expectation values.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_TASK_H
#define MPIQ_TASK_H

#include <stddef.h>
#include <stdint.h>

#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_waveform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MPIQ_TASK_CIRCUIT = 0,
    MPIQ_TASK_WAVEFORM = 1
} MPIQ_TaskKind;

typedef struct MPIQ_Task MPIQ_Task;

MPIQ_Task *MPIQ_Task_create_circuit(const MPIQ_Circuit *circuit,
                                    uint64_t task_id);
MPIQ_Task *MPIQ_Task_create_waveform(const MPIQ_Waveform *waveform,
                                     uint64_t task_id);
void MPIQ_Task_free(MPIQ_Task *task);

uint64_t MPIQ_Task_id(const MPIQ_Task *task);
MPIQ_TaskKind MPIQ_Task_kind(const MPIQ_Task *task);
const MPIQ_Circuit *MPIQ_Task_circuit(const MPIQ_Task *task);
const MPIQ_Waveform *MPIQ_Task_waveform(const MPIQ_Task *task);

int MPIQ_Task_serialize(const MPIQ_Task *task, void **buf, size_t *len);
MPIQ_Task *MPIQ_Task_deserialize(const void *buf, size_t len);

/*
 * Export a circuit task as JSON for external backend adapters.  The result is
 * a NUL-terminated UTF-8 string allocated with malloc(); the caller owns it.
 * Waveform tasks are rejected with MPIQ_ERR_UNSUPPORTED.
 */
int MPIQ_Task_write_json(const MPIQ_Task *task, char **buf, size_t *len);

/* ------------------------------------------------------------------------- */
/* Results                                                                   */
/* ------------------------------------------------------------------------- */

typedef struct MPIQ_Result MPIQ_Result;

MPIQ_Result *MPIQ_Result_create(uint64_t task_id, uint32_t n_qubits);
void MPIQ_Result_free(MPIQ_Result *result);

uint64_t MPIQ_Result_task_id(const MPIQ_Result *result);
int MPIQ_Result_status(const MPIQ_Result *result);
int MPIQ_Result_set_status(MPIQ_Result *result, int status);
uint32_t MPIQ_Result_n_qubits(const MPIQ_Result *result);
uint64_t MPIQ_Result_n_shots(const MPIQ_Result *result);
void MPIQ_Result_set_n_shots(MPIQ_Result *result, uint64_t shots);

uint32_t MPIQ_Result_n_expectations(const MPIQ_Result *result);
int MPIQ_Result_add_expectation(MPIQ_Result *result, double value);
double MPIQ_Result_expectation(const MPIQ_Result *result, uint32_t index);
int MPIQ_Result_set_expectations(MPIQ_Result *result, const double *values,
                                 uint32_t n);

uint32_t MPIQ_Result_n_counts(const MPIQ_Result *result);
int MPIQ_Result_add_count(MPIQ_Result *result, uint64_t bitstring,
                          uint64_t count);
int MPIQ_Result_count(const MPIQ_Result *result, uint32_t index,
                      uint64_t *bitstring, uint64_t *count);

int MPIQ_Result_serialize(const MPIQ_Result *result, void **buf, size_t *len);
MPIQ_Result *MPIQ_Result_deserialize(const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_TASK_H */
