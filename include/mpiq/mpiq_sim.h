/*
 * MPI-Q built-in statevector simulation backend.
 *
 * The simulator supports up to MPIQ_SIM_MAX_QUBITS qubits (default 24,
 * configurable at run time through the backend configuration).  It applies
 * the gate set in mpiq_circuit.h and computes exact Pauli expectation values
 * from the final statevector.  Measurement counts are sampled from the final
 * statevector in the computational basis.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_SIM_H
#define MPIQ_SIM_H

#include <stdint.h>

#include "mpiq/mpiq_task.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPIQ_SIM_DEFAULT_MAX_QUBITS 24u
#define MPIQ_SIM_HARD_MAX_QUBITS 24u

/*
 * Execute a circuit task directly with the built-in simulator.  This is the
 * function used by the "sim" backend; it is exposed for unit tests and for
 * applications that want to use the simulator without the backend registry.
 */
int MPIQ_Sim_execute(const MPIQ_Circuit *circuit, MPIQ_Result *result);

/* Configure the simulator globally (thread-safe).  max_qubits must be > 0. */
int MPIQ_Sim_set_limits(uint32_t max_qubits);

/* Current limit. */
uint32_t MPIQ_Sim_max_qubits(void);

/* Set the sampling seed (thread-safe).  0 selects the default seed. */
int MPIQ_Sim_set_seed(uint64_t seed);
uint64_t MPIQ_Sim_seed(void);

/*
 * Compute the fidelity of the circuit's final statevector with the n-qubit
 * GHZ state (|0...0> + |1...1>)/sqrt(2).  This is a simulator-only
 * verification helper used by the GHZ test and the sampling workload; it does
 * not execute through a backend.
 */
int MPIQ_Sim_ghz_fidelity(const MPIQ_Circuit *circuit, double *fidelity);

/*
 * Set a process-local stream identifier mixed into every sampling seed.
 * The runtime sets this to the process's qrank so that different quantum
 * workers produce independent samples for the same task id.
 */
int MPIQ_Sim_set_stream_id(uint64_t stream_id);
uint64_t MPIQ_Sim_stream_id(void);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_SIM_H */
