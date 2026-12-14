/*
 * Compute-intensive distributed VQE suite member.
 *
 * One classical controller distributes the terms of a 10-qubit
 * transverse-field Ising chain across the available quantum workers.
 * Each worker executes a 12-layer parameterized ansatz with its assigned
 * Pauli observables; the controller sums the expectations and performs a
 * finite-difference optimization over 120 iterations (28,921 evaluations).
 * The workload exercises the hybrid task/result path in a closed classical-
 * quantum loop and records the controller, communication, and worker-compute
 * segments.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

#define TAG_VQE_TASK 21
#define TAG_VQE_RESULT 22
#define TAG_VQE_STOP 23
#define TAG_VQE_PHASE_COUNT 24
#define TAG_VQE_PHASE_DATA 25
#define TAG_SHADOW_STOP 99
#define MAX_BYTES (2u * 1024u * 1024u)
#define MAX_WORKERS 64
#define N_QUBITS 10
#define N_QUBITS_TERMS (N_QUBITS - 1)
#define N_TERMS (2 * N_QUBITS - 1)
#define N_LAYERS 12
#define N_PARAMS (N_QUBITS * N_LAYERS)
#define VQE_ITERATIONS 120
#define VQE_EVALUATIONS (1 + (2 * N_PARAMS + 1) * VQE_ITERATIONS)
#define MAX_PHASE_RECORDS 40000

typedef struct {
    int eval_id;
    uint64_t first_task;
    int n_tasks;
    double total_ms;
    double build_ms;
    double post_ms;
    double wait_ms;
    double parse_ms;
    double post_end_ms;
    double wait_end_ms;
} vqe_controller_phase_t;

typedef struct {
    uint64_t task_id;
    double compute_ms;
    double compute_end_ms;
    double recv_done_ms;
    double ready_ms;
} vqe_task_phase_t;

static vqe_controller_phase_t g_controller_phases[MAX_PHASE_RECORDS];
static int g_controller_phase_count;
static int g_active_workers;

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}


static double term_coefficient(int term)
{
    return term < N_QUBITS_TERMS ? -1.0 : -0.5;
}

static void term_string(int term, char *buf)
{
    int q;
    for (q = 0; q < N_QUBITS; q++) {
        buf[q] = 'I';
    }
    buf[N_QUBITS] = '\0';
    if (term < N_QUBITS_TERMS) {
        buf[term] = 'Z';
        buf[term + 1] = 'Z';
    } else {
        buf[term - N_QUBITS_TERMS] = 'X';
    }
}

static MPIQ_Circuit *build_ansatz(const double *theta, int worker_term,
                                  int n_terms)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(N_QUBITS);
    char pauli[N_QUBITS + 1];
    int t;
    int q;
    int layer;

    if (c == NULL) {
        return NULL;
    }
    for (layer = 0; layer < N_LAYERS; layer++) {
        for (q = 0; q < N_QUBITS; q++) {
            if (MPIQ_Circuit_ry(c, (uint32_t)q,
                                 theta[layer * N_QUBITS + q]) !=
                MPIQ_SUCCESS) {
                MPIQ_Circuit_free(c);
                return NULL;
            }
        }
        for (q = 0; q < N_QUBITS - 1; q++) {
            if (MPIQ_Circuit_cnot(c, (uint32_t)q, (uint32_t)(q + 1)) !=
                MPIQ_SUCCESS) {
                MPIQ_Circuit_free(c);
                return NULL;
            }
        }
    }
    for (t = 0; t < n_terms; t++) {
        int term = worker_term + t;
        term_string(term, pauli);
        if (MPIQ_Circuit_add_pauli_term(c, term_coefficient(term), pauli) !=
            MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    return c;
}

static int execute_vqe_local(const uint8_t *task_bytes, size_t len,
                             void **out, size_t *out_len, uint64_t *task_id,
                             double *compute_ms, double *compute_end_ms)
{
    MPIQ_Task *task;
    MPIQ_Result *result;
    const MPIQ_Circuit *circuit;
    const MPIQ_BackendOps *backend = MPIQ_Backend_current();
    double started;
    double finished;
    int rc;

    if (task_bytes == NULL || out == NULL || out_len == NULL ||
        task_id == NULL) {
        return MPIQ_ERR_INVALID;
    }
    *out = NULL;
    *out_len = 0;
    if (backend == NULL) {
        return MPIQ_ERR_UNSUPPORTED;
    }
    task = MPIQ_Task_deserialize(task_bytes, len);
    if (task == NULL) {
        return MPIQ_ERR_PROTOCOL;
    }
    circuit = MPIQ_Task_circuit(task);
    if (circuit == NULL) {
        MPIQ_Task_free(task);
        return MPIQ_ERR_PROTOCOL;
    }
    *task_id = MPIQ_Task_id(task);
    result = MPIQ_Result_create(*task_id, MPIQ_Circuit_n_qubits(circuit));
    if (result == NULL) {
        MPIQ_Task_free(task);
        return MPIQ_ERR_NOMEM;
    }
    started = now_ms();
    rc = backend->execute(task, result);
    finished = now_ms();
    if (compute_ms != NULL) {
        *compute_ms = finished - started;
    }
    if (compute_end_ms != NULL) {
        *compute_end_ms = finished;
    }
    if (rc != MPIQ_SUCCESS) {
        MPIQ_Result_free(result);
        MPIQ_Task_free(task);
        return rc;
    }
    rc = MPIQ_Result_serialize(result, out, out_len);
    MPIQ_Result_free(result);
    MPIQ_Task_free(task);
    return rc;
}

static int collect_quantum_ranks(MPIQ_Comm *world, MPIQ_Rank *ranks,
                                 int capacity)
{
    int size;
    int i;
    int count = 0;
    (void)MPIQ_Comm_size(world, &size);
    for (i = 0; i < size && count < capacity; i++) {
        MPIQ_Rank r;
        if (MPIQ_Comm_index_to_rank(world, i, &r) == MPIQ_SUCCESS &&
            r.kind == MPIQ_RANK_QUANTUM) {
            ranks[count++] = r;
        }
    }
    return count;
}

static void emit_line(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) {
        return;
    }
    if ((size_t)n >= sizeof(buf)) {
        n = (int)sizeof(buf) - 1;
    }
    {
        size_t off = 0;
        while (off < (size_t)n) {
            ssize_t written = write(STDOUT_FILENO, buf + off,
                                    (size_t)n - off);
            if (written <= 0) {
                break;
            }
            off += (size_t)written;
        }
    }
}

static void load_active_workers(void)
{
    const char *v = getenv("MPIQ_ACTIVE_WORKERS");
    char *end = NULL;
    unsigned long parsed;

    if (v == NULL || v[0] == '\0') {
        return;
    }
    parsed = strtoul(v, &end, 10);
    if (end != NULL && *end == '\0' && parsed > 0 && parsed < 64) {
        g_active_workers = (int)parsed;
    }
}

static int create_active_comm(MPIQ_Comm *world, MPIQ_Comm **active,
                              int *is_active)
{
    int rank;
    int size;
    int i;
    int rc;
    int *ranks;

    *active = world;
    *is_active = 1;
    if (g_active_workers <= 0) {
        return MPIQ_SUCCESS;
    }
    if (MPIQ_Comm_rank(world, &rank) != MPIQ_SUCCESS ||
        MPIQ_Comm_size(world, &size) != MPIQ_SUCCESS) {
        return MPIQ_ERR_STATE;
    }
    if (g_active_workers >= size) {
        return MPIQ_ERR_INVALID;
    }
    if (rank > g_active_workers) {
        *active = NULL;
        *is_active = 0;
        return MPIQ_SUCCESS;
    }
    if (g_active_workers == size - 1) {
        return MPIQ_SUCCESS;
    }
    ranks = (int *)malloc((size_t)(g_active_workers + 1) * sizeof(int));
    if (ranks == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    for (i = 0; i <= g_active_workers; i++) {
        ranks[i] = i;
    }
    *active = NULL;
    rc = MPIQ_Comm_create_group(world, ranks, g_active_workers + 1, active);
    free(ranks);
    return rc;
}

static int send_shadow_stops(MPIQ_Comm *world)
{
    int size;
    int i;

    if (g_active_workers <= 0) {
        return MPIQ_SUCCESS;
    }
    if (MPIQ_Comm_size(world, &size) != MPIQ_SUCCESS) {
        return MPIQ_ERR_STATE;
    }
    for (i = g_active_workers + 1; i < size; i++) {
        MPIQ_Rank rank;
        unsigned char stop = 0;
        int rc;

        if (MPIQ_Comm_index_to_rank(world, i, &rank) != MPIQ_SUCCESS) {
            return MPIQ_ERR_STATE;
        }
        rc = MPIQ_Send(&stop, 1, MPIQ_BYTES, rank, TAG_SHADOW_STOP,
                       world);
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }
    return MPIQ_SUCCESS;
}

/*
 * Shadow VQE node: execute the same number of local evaluations as an active
 * worker, with the same per-worker ansatz/term count, task/result
 * serialization, and backend path.  It does not join the active communicator
 * and does not exchange task/result data; only the final stop control message
 * is received from the controller.
 */
static int run_shadow(MPIQ_Comm *world)
{
    double theta[N_PARAMS] = {0.0};
    int n_terms = (N_TERMS + g_active_workers - 1) / g_active_workers;
    MPIQ_Circuit *circuit;
    MPIQ_Task *task;
    void *task_bytes = NULL;
    size_t task_len = 0;
    MPIQ_Request *stop_req = NULL;
    unsigned char stop = 0;
    int evaluation;
    int rc;

    circuit = build_ansatz(theta, 0, n_terms);
    if (circuit == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    task = MPIQ_Task_create_circuit(circuit, 1);
    MPIQ_Circuit_free(circuit);
    if (task == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    rc = MPIQ_Task_serialize(task, &task_bytes, &task_len);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = MPIQ_Irecv(&stop, 1, MPIQ_BYTES, MPIQ_CLASSICAL_RANK(0),
                    TAG_SHADOW_STOP, world, &stop_req);
    if (rc != MPIQ_SUCCESS) {
        free(task_bytes);
        return rc;
    }
    for (evaluation = 0; evaluation < VQE_EVALUATIONS; evaluation++) {
        void *out = NULL;
        size_t out_len = 0;
        uint64_t task_id = 0;
        double compute_ms = 0.0;
        double compute_end_ms = 0.0;

        rc = execute_vqe_local((const uint8_t *)task_bytes, task_len,
                               &out, &out_len, &task_id, &compute_ms,
                               &compute_end_ms);
        free(out);
        (void)task_id;
        (void)compute_ms;
        (void)compute_end_ms;
        if (rc != MPIQ_SUCCESS) {
            break;
        }
    }
    if (rc == MPIQ_SUCCESS) {
        rc = MPIQ_Wait(stop_req, NULL);
    }
    (void)MPIQ_Request_free(stop_req);
    free(task_bytes);
    return rc;
}

static int evaluate(MPIQ_Comm *world, const MPIQ_Rank *workers, int n_workers,
                    const double *theta, uint64_t *task_counter,
                    int eval_id, double *energy)
{
    void *task_bufs[MAX_WORKERS] = {0};
    char *result_bufs[MAX_WORKERS] = {0};
    size_t task_lens[MAX_WORKERS] = {0};
    int first_terms[MAX_WORKERS] = {0};
    int term_counts[MAX_WORKERS] = {0};
    MPIQ_Request *send_reqs[MAX_WORKERS] = {0};
    MPIQ_Request *recv_reqs[MAX_WORKERS] = {0};
    MPIQ_Request *all_reqs[2 * MAX_WORKERS] = {0};
    MPIQ_Status statuses[2 * MAX_WORKERS];
    int posted = 0;
    int waited = 0;
    int w;
    int t;
    int rc = MPIQ_SUCCESS;
    double sum = 0.0;
    uint64_t first_task = *task_counter;
    double started;
    double built;
    double posted_at;
    double waited_at;
    double finished;
    int terms_per_worker = N_TERMS / n_workers;
    int extra = N_TERMS % n_workers;

    started = now_ms();

    /*
     * Build every worker's task and post all receives before posting the
     * sends.  The workers then execute concurrently, and the controller
     * waits once for the whole batch instead of serializing one worker at a
     * time.
     */
    for (w = 0; w < n_workers; w++) {
        int first_term = 0;
        int n_terms;
        int j;
        MPIQ_Circuit *c;
        MPIQ_Task *task;

        for (j = 0; j < w; j++) {
            first_term += terms_per_worker + (j < extra ? 1 : 0);
        }
        n_terms = terms_per_worker + (w < extra ? 1 : 0);
        first_terms[w] = first_term;
        term_counts[w] = n_terms;
        c = build_ansatz(theta, first_term, n_terms);
        if (c == NULL) {
            rc = MPIQ_ERR_NOMEM;
            goto out;
        }
        task = MPIQ_Task_create_circuit(c, (*task_counter)++);
        MPIQ_Circuit_free(c);
        if (task == NULL) {
            rc = MPIQ_ERR_NOMEM;
            goto out;
        }
        rc = MPIQ_Task_serialize(task, &task_bufs[w], &task_lens[w]);
        MPIQ_Task_free(task);
        if (rc != MPIQ_SUCCESS) {
            goto out;
        }
        result_bufs[w] = (char *)malloc(MAX_BYTES);
        if (result_bufs[w] == NULL) {
            rc = MPIQ_ERR_NOMEM;
            goto out;
        }
    }
    built = now_ms();
    posted = 1;
    for (w = 0; w < n_workers; w++) {
        rc = MPIQ_Irecv(result_bufs[w], MAX_BYTES, MPIQ_RESULT,
                        workers[w], TAG_VQE_RESULT, world, &recv_reqs[w]);
        if (rc != MPIQ_SUCCESS) {
            goto out;
        }
    }
    for (w = 0; w < n_workers; w++) {
        rc = MPIQ_Isend(task_bufs[w], task_lens[w], MPIQ_TASK,
                        workers[w], TAG_VQE_TASK, world, &send_reqs[w]);
        if (rc != MPIQ_SUCCESS) {
            goto out;
        }
    }
    posted_at = now_ms();
    for (w = 0; w < n_workers; w++) {
        all_reqs[w] = send_reqs[w];
        all_reqs[n_workers + w] = recv_reqs[w];
    }
    rc = MPIQ_Waitall((size_t)(2 * n_workers), all_reqs, statuses);
    waited = 1;
    waited_at = now_ms();
    if (rc != MPIQ_SUCCESS) {
        goto out;
    }
    for (w = 0; w < n_workers; w++) {
        if (statuses[w].error != MPIQ_SUCCESS) {
            rc = statuses[w].error;
            goto out;
        }
        if (statuses[n_workers + w].error != MPIQ_SUCCESS) {
            rc = statuses[n_workers + w].error;
            goto out;
        }
    }
    for (w = 0; w < n_workers; w++) {
        int j;
        MPIQ_Result *result = MPIQ_Result_deserialize(
            result_bufs[w], statuses[n_workers + w].count);
        if (result == NULL) {
            rc = MPIQ_ERR_PROTOCOL;
            goto out;
        }
        if ((int)MPIQ_Result_n_expectations(result) != term_counts[w]) {
            MPIQ_Result_free(result);
            rc = MPIQ_ERR_PROTOCOL;
            goto out;
        }
        for (j = 0; j < term_counts[w]; j++) {
            t = first_terms[w] + j;
            sum += term_coefficient(t) *
                   MPIQ_Result_expectation(result, (uint32_t)j);
        }
        MPIQ_Result_free(result);
    }
    finished = now_ms();
    if (g_controller_phase_count < MAX_PHASE_RECORDS) {
        vqe_controller_phase_t *phase =
            &g_controller_phases[g_controller_phase_count++];
        phase->eval_id = eval_id;
        phase->first_task = first_task;
        phase->n_tasks = n_workers;
        phase->total_ms = finished - started;
        phase->build_ms = built - started;
        phase->post_ms = posted_at - built;
        phase->wait_ms = waited_at - posted_at;
        phase->parse_ms = finished - waited_at;
        phase->post_end_ms = posted_at;
        phase->wait_end_ms = waited_at;
    }
    *energy = sum;
    rc = MPIQ_SUCCESS;

out:
    if (posted && !waited) {
        /*
         * A request-posting failure leaves pending requests holding these
         * buffers.  Abort rather than freeing memory that the I/O thread may
         * still touch.
         */
        (void)MPIQ_Abort(rc == MPIQ_SUCCESS ? MPIQ_ERR_INTERRUPTED : rc);
        return rc;
    }
    if (waited) {
        for (w = 0; w < n_workers; w++) {
            if (send_reqs[w] != NULL) {
                (void)MPIQ_Request_free(send_reqs[w]);
            }
            if (recv_reqs[w] != NULL) {
                (void)MPIQ_Request_free(recv_reqs[w]);
            }
        }
    }
    for (w = 0; w < n_workers; w++) {
        free(task_bufs[w]);
        free(result_bufs[w]);
    }
    return rc;
}

static int run_controller(MPIQ_Comm *world)
{
    MPIQ_Rank workers[MAX_WORKERS];
    int n_workers = collect_quantum_ranks(world, workers, MAX_WORKERS);
    double theta[N_PARAMS];
    uint64_t task_counter = 1;
    int init_i;

    for (init_i = 0; init_i < N_PARAMS; init_i++) {
        theta[init_i] = 0.01 * sin(0.7 * (double)init_i + 1.0);
    }
    double energy = 0.0;
    double lr = 0.05;
    double delta = 0.02;
    int iter;
    int p;
    int rc;
    int i;
    int evaluations = 0;
    double started;
    double elapsed;

    if (n_workers == 0) {
        fprintf(stderr, "VQE: no quantum workers configured\n");
        return 1;
    }
    emit_line("VQE: %d quantum worker(s)\n", n_workers);
    started = now_ms();
    rc = evaluate(world, workers, n_workers, theta, &task_counter,
                  evaluations, &energy);
    evaluations++;
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "VQE: initial evaluation failed: %s\n",
                MPIQ_Error_string(rc));
        return 1;
    }
    emit_line("VQE iter 0 energy %.6f\n", energy);
    for (iter = 1; iter <= VQE_ITERATIONS; iter++) {
        double grad[N_PARAMS];
        for (p = 0; p < N_PARAMS; p++) {
            double tp[N_PARAMS];
            double tm[N_PARAMS];
            double ep;
            double em;
            memcpy(tp, theta, sizeof(tp));
            memcpy(tm, theta, sizeof(tm));
            tp[p] += delta;
            tm[p] -= delta;
            rc = evaluate(world, workers, n_workers, tp, &task_counter,
                          evaluations, &ep);
            evaluations++;
            if (rc != MPIQ_SUCCESS) {
                fprintf(stderr, "VQE: evaluation failed: %s\n",
                        MPIQ_Error_string(rc));
                return 1;
            }
            rc = evaluate(world, workers, n_workers, tm, &task_counter,
                          evaluations, &em);
            evaluations++;
            if (rc != MPIQ_SUCCESS) {
                fprintf(stderr, "VQE: evaluation failed: %s\n",
                        MPIQ_Error_string(rc));
                return 1;
            }
            grad[p] = (ep - em) / (2.0 * delta);
        }
        for (p = 0; p < N_PARAMS; p++) {
            theta[p] -= lr * grad[p];
        }
        rc = evaluate(world, workers, n_workers, theta, &task_counter,
                      evaluations, &energy);
        evaluations++;
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "VQE: evaluation failed: %s\n",
                    MPIQ_Error_string(rc));
            return 1;
        }
        emit_line("VQE iter %d energy %.6f\n", iter, energy);
    }
    elapsed = now_ms() - started;
    emit_line("VQE: %d evaluations, %.3f ms total, %.3f ms/evaluation\n",
              evaluations, elapsed, elapsed / (double)evaluations);
    emit_line("suite vqe correctness workers=%d evaluations=%d "
              "final_energy=%.6f\n", n_workers, evaluations, energy);
    /*
     * Stop each worker and collect its phase records.  The records are
     * aggregated into one summary line because this workload has tens of
     * thousands of evaluations per run.
     */
    {
        uint64_t max_task = task_counter;
        double *recv_by_task = (double *)calloc((size_t)max_task,
                                                sizeof(double));
        double *ready_by_task = (double *)calloc((size_t)max_task,
                                                 sizeof(double));
        double sum_controller = 0.0;
        double sum_comm_out = 0.0;
        double sum_comm_in = 0.0;
        double sum_worker = 0.0;
        double sum_total = 0.0;
        double sum_closure = 0.0;
        int valid = 0;

        if (recv_by_task == NULL || ready_by_task == NULL) {
            free(recv_by_task);
            free(ready_by_task);
            return 1;
        }
        for (i = 0; i < n_workers; i++) {
            MPIQ_Status status;
            unsigned char stop = 0;
            uint64_t count = 0;
            vqe_task_phase_t *records = NULL;
            uint64_t j;

            rc = MPIQ_Send(&stop, 1, MPIQ_BYTES, workers[i], TAG_VQE_STOP,
                           world);
            if (rc != MPIQ_SUCCESS) {
                free(recv_by_task);
                free(ready_by_task);
                return 1;
            }
            rc = MPIQ_Recv(&count, sizeof(count), MPIQ_BYTES, workers[i],
                           TAG_VQE_PHASE_COUNT, world, &status);
            if (rc != MPIQ_SUCCESS || count > MAX_PHASE_RECORDS) {
                free(recv_by_task);
                free(ready_by_task);
                return 1;
            }
            if (count > 0) {
                records = (vqe_task_phase_t *)malloc(
                    sizeof(vqe_task_phase_t) * (size_t)count);
                if (records == NULL) {
                    free(recv_by_task);
                    free(ready_by_task);
                    return 1;
                }
                rc = MPIQ_Recv(records,
                               sizeof(vqe_task_phase_t) * (size_t)count,
                               MPIQ_BYTES, workers[i],
                               TAG_VQE_PHASE_DATA, world, &status);
                if (rc != MPIQ_SUCCESS) {
                    free(records);
                    free(recv_by_task);
                    free(ready_by_task);
                    return 1;
                }
            }
            for (j = 0; j < count; j++) {
                if (records[j].task_id < max_task) {
                    recv_by_task[records[j].task_id] =
                        records[j].recv_done_ms;
                    ready_by_task[records[j].task_id] =
                        records[j].ready_ms;
                }
            }
            free(records);
        }
        for (i = 0; i < g_controller_phase_count; i++) {
            const vqe_controller_phase_t *phase = &g_controller_phases[i];
            uint64_t t;
            double recv_max = 0.0;
            double ready_max = 0.0;
            double controller;
            double comm_out;
            double comm_in;
            double worker;
            double closure;

            for (t = phase->first_task;
                 t < phase->first_task + (uint64_t)phase->n_tasks; t++) {
                if (t < max_task && recv_by_task[t] > recv_max) {
                    recv_max = recv_by_task[t];
                }
                if (t < max_task && ready_by_task[t] > ready_max) {
                    ready_max = ready_by_task[t];
                }
            }
            if (recv_max <= 0.0 || ready_max < recv_max) {
                continue;
            }
            controller = phase->build_ms + phase->post_ms +
                         phase->parse_ms;
            comm_out = recv_max - phase->post_end_ms;
            worker = ready_max - recv_max;
            comm_in = phase->wait_end_ms - ready_max;
            closure = phase->total_ms -
                      (controller + comm_out + worker + comm_in);
            sum_controller += controller;
            sum_comm_out += comm_out;
            sum_comm_in += comm_in;
            sum_worker += worker;
            sum_total += phase->total_ms;
            sum_closure += closure;
            valid++;
        }
        if (valid > 0) {
            emit_line("suite vqe phase workers=%d evaluations=%d "
                      "controller_ms=%.6f comm_out_ms=%.6f "
                      "comm_in_ms=%.6f worker_ms=%.6f total_ms=%.6f "
                      "closure_ms=%.6f\n",
                      n_workers, valid, sum_controller / valid,
                      sum_comm_out / valid, sum_comm_in / valid,
                      sum_worker / valid, sum_total / valid,
                      sum_closure / valid);
        }
        free(recv_by_task);
        free(ready_by_task);
    }
    return 0;
}

static int run_worker(MPIQ_Comm *world)
{
    char *task_buf = (char *)malloc(MAX_BYTES);
    vqe_task_phase_t task_phases[MAX_PHASE_RECORDS];
    int task_phase_count = 0;
    int rc;

    if (task_buf == NULL) {
        return 1;
    }
    if (MPIQ_Backend_current() == NULL) {
        fprintf(stderr, "VQE worker has no backend\n");
        free(task_buf);
        return 1;
    }
    for (;;) {
        MPIQ_Status status;
        void *out = NULL;
        size_t out_len = 0;
        uint64_t task_id = 0;
        double compute_ms = 0.0;
        double compute_end_ms = 0.0;
        double recv_done_ms = 0.0;
        double ready_ms = 0.0;
        int tag;

        rc = MPIQ_Recv(task_buf, MAX_BYTES, MPIQ_BYTES,
                       MPIQ_CLASSICAL_RANK(0), MPIQ_ANY_TAG, world, &status);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "VQE worker recv failed: %s\n",
                    MPIQ_Error_string(rc));
            free(task_buf);
            return 1;
        }
        tag = status.tag;
        if (tag == TAG_VQE_STOP) {
            break;
        }
        if (tag != TAG_VQE_TASK) {
            continue;
        }
        /* Task bytes have arrived; deserialization and execution follow. */
        recv_done_ms = now_ms();
        rc = execute_vqe_local((const uint8_t *)task_buf, status.count,
                               &out, &out_len, &task_id, &compute_ms,
                               &compute_end_ms);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "VQE local execution failed: %s\n",
                    MPIQ_Error_string(rc));
            free(task_buf);
            return 1;
        }
        /* Result is serialized; the worker starts its return path next. */
        ready_ms = now_ms();
        if (task_phase_count < MAX_PHASE_RECORDS) {
            vqe_task_phase_t *phase = &task_phases[task_phase_count++];
            phase->task_id = task_id;
            phase->compute_ms = compute_ms;
            phase->compute_end_ms = compute_end_ms;
            phase->recv_done_ms = recv_done_ms;
            phase->ready_ms = ready_ms;
        }
        rc = MPIQ_Send(out, out_len, MPIQ_RESULT, MPIQ_CLASSICAL_RANK(0),
                       TAG_VQE_RESULT, world);
        free(out);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "VQE worker cannot send result: %s\n",
                    MPIQ_Error_string(rc));
            free(task_buf);
            return 1;
        }
    }
    /*
     * Return the phase records to the controller so that one process
     * writes the final log lines.  Concurrent rank output can interleave
     * even when writes are line-sized, which would corrupt the records.
     */
    {
        uint64_t count = (uint64_t)task_phase_count;
        rc = MPIQ_Send(&count, sizeof(count), MPIQ_BYTES,
                       MPIQ_CLASSICAL_RANK(0), TAG_VQE_PHASE_COUNT, world);
        if (rc == MPIQ_SUCCESS && task_phase_count > 0) {
            rc = MPIQ_Send(task_phases,
                           sizeof(task_phases[0]) * (size_t)task_phase_count,
                           MPIQ_BYTES, MPIQ_CLASSICAL_RANK(0),
                           TAG_VQE_PHASE_DATA, world);
        }
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "VQE worker cannot return phase data: %s\n",
                    MPIQ_Error_string(rc));
            free(task_buf);
            return 1;
        }
    }
    free(task_buf);
    return 0;
}

int main(int argc, char **argv)
{
    MPIQ_Comm *world;
    MPIQ_Comm *active = NULL;
    int qrank = -1;
    int is_active = 1;
    int is_controller = 0;
    int rc;
    int local_rc;

    load_active_workers();
    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        return 1;
    }
    world = MPIQ_Comm_world();
    rc = create_active_comm(world, &active, &is_active);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "VQE active communicator failed: %s\n",
                MPIQ_Error_string(rc));
        (void)MPIQ_Abort(rc);
        return 1;
    }
    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "VQE start barrier failed: %s\n",
                MPIQ_Error_string(rc));
        (void)MPIQ_Abort(rc);
        return 1;
    }
    if (!is_active) {
        local_rc = run_shadow(world);
    } else {
        (void)MPIQ_Comm_qrank(active, &qrank);
        if (qrank < 0) {
            local_rc = run_controller(active);
            is_controller = 1;
        } else {
            local_rc = run_worker(active);
        }
    }
    if (is_controller) {
        rc = send_shadow_stops(world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "VQE shadow stop failed: %s\n",
                    MPIQ_Error_string(rc));
            local_rc = 1;
        }
    }
    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "VQE barrier failed: %s\n", MPIQ_Error_string(rc));
        local_rc = 1;
    }
    if (is_active && active != NULL && active != world) {
        (void)MPIQ_Comm_free(active);
    }
    rc = MPIQ_Finalize();
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "VQE finalize failed: %s\n", MPIQ_Error_string(rc));
        local_rc = 1;
    }
    return local_rc;
}
