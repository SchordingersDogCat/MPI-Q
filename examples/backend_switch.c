/*
 * MPI-Q backend switch demo.
 *
 * The same application code runs against the simulation backend or the
 * mock-device backend.  The classical controller builds a circuit task,
 * sends it to the first quantum worker, and receives a result.  The worker
 * executes the task through MPIQ_Backend_current(), so changing the backend
 * only changes the configuration file.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_task.h"

#define TAG_TASK 11
#define TAG_RESULT 12
#define MAX_TASK_BYTES (4u * 1024u * 1024u)

static MPIQ_Circuit *build_circuit(void)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(2);
    if (c == NULL) {
        return NULL;
    }
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS ||
        MPIQ_Circuit_cnot(c, 0, 1) != MPIQ_SUCCESS ||
        MPIQ_Circuit_add_pauli_term(c, 1.0, "ZZ") != MPIQ_SUCCESS ||
        MPIQ_Circuit_add_pauli_term(c, 1.0, "XX") != MPIQ_SUCCESS ||
        MPIQ_Circuit_set_shots(c, 200) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    return c;
}

static int run_controller(MPIQ_Comm *world)
{
    MPIQ_Circuit *c = build_circuit();
    MPIQ_Task *task = NULL;
    void *task_buf = NULL;
    size_t task_len = 0;
    char *result_buf = NULL;
    MPIQ_Status status;
    int rc;

    if (c == NULL) {
        fprintf(stderr, "cannot build circuit\n");
        return 1;
    }
    task = MPIQ_Task_create_circuit(c, 1001);
    MPIQ_Circuit_free(c);
    if (task == NULL) {
        fprintf(stderr, "cannot create task\n");
        return 1;
    }
    rc = MPIQ_Task_serialize(task, &task_buf, &task_len);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot serialize task: %s\n",
                MPIQ_Error_string(rc));
        return 1;
    }
    rc = MPIQ_Send(task_buf, task_len, MPIQ_TASK, MPIQ_QUANTUM_RANK(0),
                   TAG_TASK, world);
    free(task_buf);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot send task: %s\n", MPIQ_Error_string(rc));
        return 1;
    }

    result_buf = (char *)malloc(MAX_TASK_BYTES);
    if (result_buf == NULL) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    rc = MPIQ_Recv(result_buf, MAX_TASK_BYTES, MPIQ_RESULT,
                   MPIQ_QUANTUM_RANK(0), TAG_RESULT, world, &status);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot receive result: %s\n",
                MPIQ_Error_string(rc));
        free(result_buf);
        return 1;
    }
    {
        MPIQ_Result *result = MPIQ_Result_deserialize(result_buf, status.count);
        if (result == NULL) {
            fprintf(stderr, "cannot deserialize result\n");
            free(result_buf);
            return 1;
        }
        printf("controller: task=%llu status=%s expectations=%.3f,%.3f "
               "shots=%llu counts=%u\n",
               (unsigned long long)MPIQ_Result_task_id(result),
               MPIQ_Error_string(MPIQ_Result_status(result)),
               MPIQ_Result_n_expectations(result) > 0
                   ? MPIQ_Result_expectation(result, 0)
                   : 0.0,
               MPIQ_Result_n_expectations(result) > 1
                   ? MPIQ_Result_expectation(result, 1)
                   : 0.0,
               (unsigned long long)MPIQ_Result_n_shots(result),
               MPIQ_Result_n_counts(result));
        MPIQ_Result_free(result);
    }
    free(result_buf);
    return 0;
}

static int run_worker(MPIQ_Comm *world)
{
    char *task_buf = (char *)malloc(MAX_TASK_BYTES);
    MPIQ_Status status;
    MPIQ_Task *task = NULL;
    MPIQ_Result *result = NULL;
    const MPIQ_BackendOps *backend = MPIQ_Backend_current();
    void *result_buf = NULL;
    size_t result_len = 0;
    int rc;

    if (task_buf == NULL) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    rc = MPIQ_Recv(task_buf, MAX_TASK_BYTES, MPIQ_TASK,
                   MPIQ_CLASSICAL_RANK(0), TAG_TASK, world, &status);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "worker cannot receive task: %s\n",
                MPIQ_Error_string(rc));
        free(task_buf);
        return 1;
    }
    task = MPIQ_Task_deserialize(task_buf, status.count);
    free(task_buf);
    if (task == NULL) {
        fprintf(stderr, "worker cannot deserialize task\n");
        return 1;
    }
    if (backend == NULL) {
        fprintf(stderr, "worker has no backend\n");
        MPIQ_Task_free(task);
        return 1;
    }
    {
        const MPIQ_Circuit *c = MPIQ_Task_circuit(task);
        if (c == NULL) {
            fprintf(stderr, "task is not a circuit\n");
            MPIQ_Task_free(task);
            return 1;
        }
        result = MPIQ_Result_create(MPIQ_Task_id(task),
                                    MPIQ_Circuit_n_qubits(c));
    }
    if (result == NULL) {
        fprintf(stderr, "cannot create result\n");
        MPIQ_Task_free(task);
        return 1;
    }
    rc = backend->execute(task, result);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "backend %s failed: %s\n", backend->name,
                MPIQ_Error_string(rc));
        MPIQ_Result_free(result);
        MPIQ_Task_free(task);
        return 1;
    }
    printf("worker: backend=%s executed task %llu\n", backend->name,
           (unsigned long long)MPIQ_Task_id(task));
    rc = MPIQ_Result_serialize(result, &result_buf, &result_len);
    MPIQ_Result_free(result);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot serialize result: %s\n",
                MPIQ_Error_string(rc));
        return 1;
    }
    rc = MPIQ_Send(result_buf, result_len, MPIQ_RESULT,
                   MPIQ_CLASSICAL_RANK(0), TAG_RESULT, world);
    free(result_buf);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "worker cannot send result: %s\n",
                MPIQ_Error_string(rc));
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    MPIQ_Comm *world;
    int qrank = -1;
    int rc;
    int local_rc = 0;

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        return 1;
    }
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_qrank(world, &qrank);
    if (qrank < 0) {
        local_rc = run_controller(world);
    } else if (qrank == 0) {
        local_rc = run_worker(world);
    }
    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "barrier failed: %s\n", MPIQ_Error_string(rc));
        local_rc = 1;
    }
    rc = MPIQ_Finalize();
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "finalize failed: %s\n", MPIQ_Error_string(rc));
        local_rc = 1;
    }
    return local_rc;
}
