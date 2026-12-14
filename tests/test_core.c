/*
 * MPI-Q core unit tests: circuit serialization, statevector execution,
 * task/result serialization, and one-rank initialization.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

static int failures = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static MPIQ_Circuit *make_bell(void)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(2);
    CHECK(c != NULL, "create circuit");
    if (c == NULL) {
        return NULL;
    }
    CHECK(MPIQ_Circuit_h(c, 0) == MPIQ_SUCCESS, "H gate");
    CHECK(MPIQ_Circuit_cnot(c, 0, 1) == MPIQ_SUCCESS, "CNOT gate");
    CHECK(MPIQ_Circuit_add_pauli_term(c, 1.0, "ZZ") == MPIQ_SUCCESS, "ZZ");
    CHECK(MPIQ_Circuit_add_pauli_term(c, 1.0, "XX") == MPIQ_SUCCESS, "XX");
    CHECK(MPIQ_Circuit_add_pauli_term(c, 1.0, "YY") == MPIQ_SUCCESS, "YY");
    CHECK(MPIQ_Circuit_set_shots(c, 200) == MPIQ_SUCCESS, "shots");
    return c;
}

static void test_circuit_roundtrip(void)
{
    MPIQ_Circuit *c = make_bell();
    MPIQ_Circuit *d;
    void *buf = NULL;
    size_t len = 0;

    if (c == NULL) {
        return;
    }
    CHECK(MPIQ_Circuit_serialize(c, &buf, &len) == MPIQ_SUCCESS,
          "serialize circuit");
    CHECK(buf != NULL && len > 0, "serialized circuit is non-empty");
    d = MPIQ_Circuit_deserialize(buf, len);
    CHECK(d != NULL, "deserialize circuit");
    if (d != NULL) {
        CHECK(MPIQ_Circuit_n_qubits(d) == 2, "qubit count");
        CHECK(MPIQ_Circuit_n_gates(d) == 2, "gate count");
        CHECK(MPIQ_Circuit_n_pauli_terms(d) == 3, "Pauli count");
        CHECK(MPIQ_Circuit_shots(d) == 200, "shots preserved");
        MPIQ_Circuit_free(d);
    }
    free(buf);
    MPIQ_Circuit_free(c);
}

static void test_simulator(void)
{
    MPIQ_Circuit *c = make_bell();
    MPIQ_Result *r;
    uint64_t shots = 0;
    uint32_t i;

    if (c == NULL) {
        return;
    }
    r = MPIQ_Result_create(7, 2);
    CHECK(r != NULL, "create result");
    if (r == NULL) {
        MPIQ_Circuit_free(c);
        return;
    }
    CHECK(MPIQ_Sim_execute(c, r) == MPIQ_SUCCESS, "sim execute");
    CHECK(MPIQ_Result_n_expectations(r) == 3, "three expectations");
    CHECK(fabs(MPIQ_Result_expectation(r, 0) - 1.0) < 1e-9, "<ZZ> = 1");
    CHECK(fabs(MPIQ_Result_expectation(r, 1) - 1.0) < 1e-9, "<XX> = 1");
    CHECK(fabs(MPIQ_Result_expectation(r, 2) + 1.0) < 1e-9, "<YY> = -1");
    CHECK(MPIQ_Result_n_shots(r) == 200, "shot count");
    for (i = 0; i < MPIQ_Result_n_counts(r); i++) {
        uint64_t bits = 0;
        uint64_t count = 0;
        CHECK(MPIQ_Result_count(r, i, &bits, &count) == MPIQ_SUCCESS,
              "count query");
        CHECK(bits == 0 || bits == 3, "Bell measurement outcome");
        shots += count;
    }
    CHECK(shots == 200, "counts sum to shots");
    MPIQ_Result_free(r);
    MPIQ_Circuit_free(c);
}

static void test_task_roundtrip(void)
{
    MPIQ_Circuit *c = make_bell();
    MPIQ_Task *t;
    MPIQ_Task *u;
    void *buf = NULL;
    size_t len = 0;

    if (c == NULL) {
        return;
    }
    t = MPIQ_Task_create_circuit(c, 99);
    CHECK(t != NULL, "create task");
    if (t == NULL) {
        MPIQ_Circuit_free(c);
        return;
    }
    CHECK(MPIQ_Task_serialize(t, &buf, &len) == MPIQ_SUCCESS,
          "serialize task");
    u = MPIQ_Task_deserialize(buf, len);
    CHECK(u != NULL, "deserialize task");
    if (u != NULL) {
        CHECK(MPIQ_Task_id(u) == 99, "task id");
        CHECK(MPIQ_Task_kind(u) == MPIQ_TASK_CIRCUIT, "task kind");
        CHECK(MPIQ_Circuit_n_qubits(MPIQ_Task_circuit(u)) == 2,
              "task circuit width");
        MPIQ_Task_free(u);
    }
    free(buf);
    MPIQ_Task_free(t);
    MPIQ_Circuit_free(c);
}

static void test_one_rank_init(void)
{
    MPIQ_Comm *world;
    int rank = -1;
    int qrank = -1;
    int rc;

    rc = MPIQ_Init_ex(NULL, NULL, "configs/world1.json");
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init_ex failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        failures++;
        return;
    }
    world = MPIQ_Comm_world();
    CHECK(world != NULL, "world communicator");
    CHECK(MPIQ_Comm_rank(world, &rank) == MPIQ_SUCCESS && rank == 0,
          "world rank");
    CHECK(MPIQ_Comm_qrank(world, &qrank) == MPIQ_SUCCESS && qrank == 0,
          "qrank");
    CHECK(MPIQ_Barrier(world) == MPIQ_SUCCESS, "single-rank barrier");
    CHECK(MPIQ_Backend_current() != NULL, "sim backend selected");
    CHECK(strcmp(MPIQ_Backend_current()->name, "sim") == 0,
          "backend name is sim");
    CHECK(MPIQ_Finalize() == MPIQ_SUCCESS, "finalize");
}

int main(void)
{
    test_circuit_roundtrip();
    test_simulator();
    test_task_roundtrip();
    test_one_rank_init();
    if (failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("test_core: all checks passed\n");
    return 0;
}
