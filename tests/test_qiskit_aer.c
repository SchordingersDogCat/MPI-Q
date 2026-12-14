/* End-to-end test for the optional Qiskit Aer simulator adapter. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_task.h"

#define TAG_TASK 21
#define TAG_RESULT 22
#define MAX_BYTES (4u * 1024u * 1024u)

static MPIQ_Circuit *build_circuit(int task)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(2);
    if (c == NULL) return NULL;
    if (task == 1) {
        if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS ||
            MPIQ_Circuit_cnot(c, 0, 1) != MPIQ_SUCCESS ||
            MPIQ_Circuit_add_pauli_term(c, 1.0, "ZZ") != MPIQ_SUCCESS ||
            MPIQ_Circuit_add_pauli_term(c, 1.0, "XX") != MPIQ_SUCCESS)
            goto fail;
    } else {
        if (MPIQ_Circuit_x(c, 0) != MPIQ_SUCCESS) goto fail;
    }
    if (MPIQ_Circuit_set_shots(c, 256) != MPIQ_SUCCESS) goto fail;
    return c;
fail:
    MPIQ_Circuit_free(c);
    return NULL;
}

static int verify_result(int task, const MPIQ_Result *result)
{
    if (MPIQ_Result_status(result) != MPIQ_SUCCESS) return 0;
    if (task == 1) {
        uint64_t shots = 0;
        if (MPIQ_Result_n_expectations(result) != 2) return 0;
        if (MPIQ_Result_expectation(result, 0) < 0.99 ||
            MPIQ_Result_expectation(result, 1) < 0.99) return 0;
        for (uint32_t i = 0; i < MPIQ_Result_n_counts(result); i++) {
            uint64_t bits, count;
            if (MPIQ_Result_count(result, i, &bits, &count) != MPIQ_SUCCESS)
                return 0;
            if (bits != 0 && bits != 3) return 0;
            shots += count;
        }
        return shots == 256 && MPIQ_Result_n_counts(result) == 2;
    } else {
        uint64_t bits, count;
        if (MPIQ_Result_n_counts(result) != 1) return 0;
        if (MPIQ_Result_count(result, 0, &bits, &count) != MPIQ_SUCCESS)
            return 0;
        return bits == 1 && count == 256;
    }
}

int main(int argc, char **argv)
{
    int rc = MPI_SUCCESS;
    int rank = -1;
    int qrank = -1;
    MPIQ_Comm *world;
    char *task_buf = NULL;
    size_t task_len = 0;
    MPIQ_Status status;

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) return 1;
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_rank(world, &rank);
    (void)MPIQ_Comm_qrank(world, &qrank);

    if (qrank < 0) {
        for (int task_id = 1; task_id <= 2; task_id++) {
            char *result_buf = NULL;
            MPIQ_Circuit *c = build_circuit(task_id);
            MPIQ_Task *task;
            MPIQ_Result *result;
            if (c == NULL) { rc = 1; break; }
            task = MPIQ_Task_create_circuit(c, (uint64_t)task_id);
            MPIQ_Circuit_free(c);
            if (task == NULL ||
                MPIQ_Task_serialize(task, (void **)&task_buf, &task_len) !=
                    MPIQ_SUCCESS) {
                MPIQ_Task_free(task);
                rc = 1;
                break;
            }
            MPIQ_Task_free(task);
            rc = MPIQ_Send(task_buf, task_len, MPIQ_TASK,
                           MPIQ_QUANTUM_RANK(0), TAG_TASK, world);
            free(task_buf);
            task_buf = NULL;
            if (rc != MPIQ_SUCCESS) break;
            result_buf = (char *)malloc(MAX_BYTES);
            if (result_buf == NULL) { rc = 1; break; }
            rc = MPIQ_Recv(result_buf, MAX_BYTES, MPIQ_RESULT,
                           MPIQ_QUANTUM_RANK(0), TAG_RESULT, world, &status);
            if (rc == MPIQ_SUCCESS) {
                result = MPIQ_Result_deserialize(result_buf, status.count);
                if (result == NULL || !verify_result(task_id, result))
                    rc = 1;
                MPIQ_Result_free(result);
            }
            free(result_buf);
            if (rc != MPIQ_SUCCESS) break;
        }
    } else {
        for (int task_id = 1; task_id <= 2; task_id++) {
            void *result_buf = NULL;
            size_t result_len = 0;
            MPIQ_Task *task;
            MPIQ_Result *result;
            const MPIQ_BackendOps *backend = MPIQ_Backend_current();
            char *buf = (char *)malloc(MAX_BYTES);
            if (buf == NULL) { rc = 1; break; }
            rc = MPIQ_Recv(buf, MAX_BYTES, MPIQ_TASK,
                           MPIQ_CLASSICAL_RANK(0), TAG_TASK, world, &status);
            if (rc != MPIQ_SUCCESS) { free(buf); break; }
            task = MPIQ_Task_deserialize(buf, status.count);
            free(buf);
            if (task == NULL || backend == NULL || backend->execute == NULL) {
                MPIQ_Task_free(task);
                rc = 1;
                break;
            }
            result = MPIQ_Result_create(MPIQ_Task_id(task),
                                        MPIQ_Circuit_n_qubits(
                                            MPIQ_Task_circuit(task)));
            if (result == NULL) { MPIQ_Task_free(task); rc = 1; break; }
            rc = backend->execute(task, result);
            if (rc == MPIQ_SUCCESS &&
                MPIQ_Result_serialize(result, &result_buf, &result_len) !=
                    MPIQ_SUCCESS)
                rc = 1;
            if (rc == MPIQ_SUCCESS)
                rc = MPIQ_Send(result_buf, result_len, MPIQ_RESULT,
                               MPIQ_CLASSICAL_RANK(0), TAG_RESULT, world);
            free(result_buf);
            MPIQ_Result_free(result);
            MPIQ_Task_free(task);
            if (rc != MPIQ_SUCCESS) break;
        }
    }
    MPIQ_Finalize();
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "qiskit_aer test failed on rank %d\n", rank);
        return 1;
    }
    if (qrank < 0) printf("qiskit_aer: all checks passed\n");
    return 0;
}
