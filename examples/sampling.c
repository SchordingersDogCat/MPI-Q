/*
 * Distributed sampling demo using MPI-Q collectives.
 *
 * The classical controller broadcasts a GHZ sampling task to all quantum
 * workers, each worker executes it with its backend, and the controller
 * gathers the measurement-count blocks with MPIQ_Gather.  A round first
 * broadcasts the serialized task length and then broadcasts exactly that
 * many bytes, so the measured cost follows the actual task size rather than
 * a padded maximum.  Result blocks are fixed-size because their shape is
 * bounded by MAX_COUNTS.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <unistd.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

#define MAX_TASK_BYTES 65536u
#define MAX_COUNTS 16u
static uint32_t g_n_qubits = 8u;
#define TAG_SHADOW_STOP 99

static uint32_t g_shots = 1000;
static int g_rounds = 3;
static uint64_t g_strong_total = 0;
static int g_active_workers = 0;

typedef struct {
    uint64_t n_counts;
    struct {
        uint64_t bitstring;
        uint64_t count;
    } counts[MAX_COUNTS];
} sample_block_t;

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

static void load_environment(void)
{
    const char *v;
    char *end = NULL;
    unsigned long long parsed;

    v = getenv("MPIQ_SAMPLING_QUBITS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= 24) {
            g_n_qubits = (uint32_t)parsed;
        }
    }
    v = getenv("MPIQ_SAMPLING_SHOTS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            parsed <= UINT32_MAX) {
            g_shots = (uint32_t)parsed;
        }
    }
    v = getenv("MPIQ_SAMPLING_ROUNDS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= 100000) {
            g_rounds = (int)parsed;
        }
    }
    v = getenv("MPIQ_SAMPLING_STRONG_TOTAL");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0') {
            g_strong_total = (uint64_t)parsed;
        }
    }
    v = getenv("MPIQ_ACTIVE_WORKERS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed < 64) {
            g_active_workers = (int)parsed;
        }
    }
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static MPIQ_Circuit *build_ghz(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(g_n_qubits);
    uint32_t i;
    if (c == NULL) {
        return NULL;
    }
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    for (i = 1; i < g_n_qubits; i++) {
        if (MPIQ_Circuit_cnot(c, i - 1, i) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    if (MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    return c;
}

static int verify_ghz_statevector(double *fidelity)
{
    MPIQ_Circuit *c = build_ghz(1);
    int rc;

    if (c == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    rc = MPIQ_Sim_ghz_fidelity(c, fidelity);
    MPIQ_Circuit_free(c);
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

static int fill_task_block(uint8_t *block, uint64_t task_id, uint32_t shots,
                           uint64_t *out_len);
static int execute_task_block(MPIQ_Comm *world, const uint8_t *task_bytes,
                              uint64_t len, sample_block_t *out);

/*
 * Execute one local Q/w-shot sampling batch per active round.  The shadow
 * uses the same task bytes, deserialization, result allocation, backend, and
 * count extraction as an active worker, but never joins the active
 * communicator and never sends task/result data.  The only MPI operations
 * are the world start barrier in main and the final stop control message.
 */
static int run_shadow(MPIQ_Comm *world)
{
    uint8_t *task_block = (uint8_t *)calloc(MAX_TASK_BYTES, 1);
    sample_block_t *result_block =
        (sample_block_t *)calloc(1, sizeof(*result_block));
    MPIQ_Request *stop_req = NULL;
    unsigned char stop = 0;
    uint32_t shots = g_shots;
    uint64_t task_len = 0;
    int round;
    int rc;

    if (g_strong_total > 0) {
        shots = (uint32_t)(g_strong_total / (uint64_t)g_active_workers);
    }
    if (task_block == NULL || result_block == NULL) {
        free(task_block);
        free(result_block);
        return MPIQ_ERR_NOMEM;
    }
    rc = MPIQ_Irecv(&stop, 1, MPIQ_BYTES, MPIQ_CLASSICAL_RANK(0),
                    TAG_SHADOW_STOP, world, &stop_req);
    if (rc != MPIQ_SUCCESS) {
        free(task_block);
        free(result_block);
        return rc;
    }
    for (round = 0; round < g_rounds; round++) {
        rc = fill_task_block(task_block, (uint64_t)round + 1, shots,
                             &task_len);
        if (rc != MPIQ_SUCCESS) {
            break;
        }
        rc = execute_task_block(world, task_block, task_len, result_block);
        if (rc != MPIQ_SUCCESS) {
            break;
        }
    }
    if (rc == MPIQ_SUCCESS) {
        rc = MPIQ_Wait(stop_req, NULL);
    }
    (void)MPIQ_Request_free(stop_req);
    free(task_block);
    free(result_block);
    return rc;
}

static int fill_task_block(uint8_t *block, uint64_t task_id, uint32_t shots,
                           uint64_t *out_len)
{
    MPIQ_Circuit *c = build_ghz(shots);
    MPIQ_Task *task;
    void *serialized = NULL;
    size_t len = 0;
    int rc;

    if (c == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    task = MPIQ_Task_create_circuit(c, task_id);
    MPIQ_Circuit_free(c);
    if (task == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    rc = MPIQ_Task_serialize(task, &serialized, &len);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (len == 0 || len > MAX_TASK_BYTES) {
        free(serialized);
        return MPIQ_ERR_OVERFLOW;
    }
    memcpy(block, serialized, len);
    free(serialized);
    *out_len = (uint64_t)len;
    return MPIQ_SUCCESS;
}

static int execute_task_block(MPIQ_Comm *world, const uint8_t *task_bytes,
                              uint64_t len, sample_block_t *out)
{
    MPIQ_Task *task;
    MPIQ_Result *result;
    const MPIQ_BackendOps *backend = MPIQ_Backend_current();
    uint32_t i;
    int rc;

    if (backend == NULL) {
        return MPIQ_ERR_UNSUPPORTED;
    }
    if (len == 0 || len > MAX_TASK_BYTES) {
        return MPIQ_ERR_PROTOCOL;
    }
    task = MPIQ_Task_deserialize(task_bytes, (size_t)len);
    if (task == NULL) {
        return MPIQ_ERR_PROTOCOL;
    }
    {
        const MPIQ_Circuit *c = MPIQ_Task_circuit(task);
        if (c == NULL) {
            MPIQ_Task_free(task);
            return MPIQ_ERR_PROTOCOL;
        }
        result = MPIQ_Result_create(MPIQ_Task_id(task),
                                    MPIQ_Circuit_n_qubits(c));
    }
    if (result == NULL) {
        MPIQ_Task_free(task);
        return MPIQ_ERR_NOMEM;
    }
    rc = backend->execute(task, result);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        MPIQ_Result_free(result);
        return rc;
    }
    memset(out, 0, sizeof(*out));
    out->n_counts = MPIQ_Result_n_counts(result);
    if (out->n_counts > MAX_COUNTS) {
        out->n_counts = MAX_COUNTS;
    }
    for (i = 0; i < (uint32_t)out->n_counts; i++) {
        (void)MPIQ_Result_count(result, i, &out->counts[i].bitstring,
                                &out->counts[i].count);
    }
    MPIQ_Result_free(result);
    (void)world;
    return MPIQ_SUCCESS;
}

static int run_controller(MPIQ_Comm *world)
{
    MPIQ_Rank workers[64];
    MPIQ_Rank root;
    int n_workers = collect_quantum_ranks(world, workers, 64);
    int size;
    uint8_t *task_block = NULL;
    sample_block_t *send_block = NULL;
    sample_block_t *recv_blocks = NULL;
    int round;
    int rc;
    int i;
    uint32_t shots;
    uint64_t expected;

    (void)MPIQ_Comm_size(world, &size);
    (void)MPIQ_Comm_index_to_rank(world, 0, &root);
    if (n_workers == 0) {
        fprintf(stderr, "sampling: no quantum workers\n");
        return 1;
    }
    {
        double ghz_fidelity = 0.0;
        rc = verify_ghz_statevector(&ghz_fidelity);
        if (rc != MPIQ_SUCCESS || ghz_fidelity < 0.999999) {
            fprintf(stderr, "sampling: GHZ statevector verification failed: "
                            "%s fidelity=%.9f\n",
                    MPIQ_Error_string(rc), ghz_fidelity);
            return 1;
        }
        printf("sampling: ghz_statevector_fidelity=%.9f\n",
               ghz_fidelity);
    }
    shots = g_shots;
    if (g_strong_total > 0) {
        if (g_strong_total < (uint64_t)n_workers ||
            g_strong_total % (uint64_t)n_workers != 0) {
            fprintf(stderr, "sampling: strong total must be a multiple of "
                            "the worker count\n");
            return 1;
        }
        shots = (uint32_t)(g_strong_total / (uint64_t)n_workers);
        if (shots == 0) {
            fprintf(stderr, "sampling: strong total yields zero shots\n");
            return 1;
        }
        expected = g_strong_total;
        printf("sampling: strong mode total_requested=%llu "
               "total_used=%llu shots_per_worker=%u workers=%d\n",
               (unsigned long long)g_strong_total,
               (unsigned long long)expected, shots, n_workers);
    } else {
        expected = (uint64_t)shots * (uint64_t)n_workers;
        printf("sampling: weak mode shots_per_worker=%u workers=%d\n",
               shots, n_workers);
    }
    task_block = (uint8_t *)calloc(MAX_TASK_BYTES, 1);
    send_block = (sample_block_t *)calloc(1, sizeof(*send_block));
    recv_blocks = (sample_block_t *)calloc((size_t)size,
                                           sizeof(*recv_blocks));
    if (task_block == NULL || send_block == NULL || recv_blocks == NULL) {
        fprintf(stderr, "sampling: out of memory\n");
        free(task_block);
        free(send_block);
        free(recv_blocks);
        return 1;
    }

    for (round = 0; round < g_rounds; round++) {
        uint64_t total = 0;
        uint64_t distinct = 0;
        uint64_t keys[64];
        uint64_t counts[64];
        uint64_t task_len = 0;
        int r;
        double started = now_ms();
        double built;
        double length_bcast_done;
        double task_bcast_done;
        double gathered;
        double finished;
        double elapsed;

        rc = fill_task_block(task_block, (uint64_t)round + 1, shots,
                             &task_len);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling: cannot build task: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        built = now_ms();
        rc = MPIQ_Bcast(&task_len, sizeof(task_len), MPIQ_BYTES, root,
                        world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling: task-length bcast failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        length_bcast_done = now_ms();
        rc = MPIQ_Bcast(task_block, (size_t)task_len, MPIQ_BYTES, root,
                        world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling: task bcast failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        task_bcast_done = now_ms();
        memset(send_block, 0, sizeof(*send_block));
        rc = MPIQ_Gather(send_block, sizeof(*send_block), MPIQ_BYTES,
                         recv_blocks, sizeof(*recv_blocks), MPIQ_BYTES,
                         root, world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling: gather failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        gathered = now_ms();
        {
            uint64_t ghz_mask = (1ULL << g_n_qubits) - 1ULL;
            int counts_ok = 1;
            for (r = 0; r < size; r++) {
                MPIQ_Rank rank;
                uint64_t block_total = 0;
                uint64_t c;

                if (MPIQ_Comm_index_to_rank(world, r, &rank) != MPIQ_SUCCESS ||
                    rank.kind != MPIQ_RANK_QUANTUM) {
                    continue;
                }
                if (recv_blocks[r].n_counts == 0 ||
                    recv_blocks[r].n_counts > MAX_COUNTS) {
                    counts_ok = 0;
                    continue;
                }
                for (c = 0; c < recv_blocks[r].n_counts; c++) {
                    uint64_t key = recv_blocks[r].counts[c].bitstring;
                    uint64_t count = recv_blocks[r].counts[c].count;
                    uint64_t k;
                    int found = 0;

                    if (key != 0 && key != ghz_mask) {
                        counts_ok = 0;
                    }
                    block_total += count;
                    for (k = 0; k < distinct; k++) {
                        if (keys[k] == key) {
                            counts[k] += count;
                            found = 1;
                            break;
                        }
                    }
                    if (!found && distinct < 64) {
                        keys[distinct] = key;
                        counts[distinct] = count;
                        distinct++;
                    }
                    total += count;
                }
                if (block_total != (uint64_t)shots) {
                    counts_ok = 0;
                }
            }
            finished = now_ms();
            elapsed = finished - started;
            printf("sampling round %d: total=%llu expected=%llu "
                   "task_bytes=%llu distinct=%llu elapsed=%.3fms "
                   "ghz_counts=%s",
                   round, (unsigned long long)total,
                   (unsigned long long)expected,
                   (unsigned long long)task_len,
                   (unsigned long long)distinct, elapsed,
                   counts_ok ? "pass" : "fail");
            for (i = 0; i < (int)distinct && i < 3; i++) {
                printf(" %llx=%llu", (unsigned long long)keys[i],
                       (unsigned long long)counts[i]);
            }
            printf("\n");
            printf("sampling phase round=%d total_ms=%.6f build_ms=%.6f "
                   "bcast_len_ms=%.6f bcast_task_ms=%.6f gather_ms=%.6f "
                   "verify_ms=%.6f gather_start_ms=%.6f "
                   "gather_end_ms=%.6f\n",
                   round, elapsed, built - started,
                   length_bcast_done - built, task_bcast_done -
                   length_bcast_done, gathered - task_bcast_done,
                   finished - gathered, task_bcast_done, gathered);
            if (!counts_ok || total != expected) {
                fprintf(stderr, "sampling round %d: GHZ count "
                                "verification failed\n", round);
                rc = MPIQ_ERR_PROTOCOL;
                break;
            }
        }
    }
    free(task_block);
    free(send_block);
    free(recv_blocks);
    return rc == MPIQ_SUCCESS ? 0 : 1;
}

static int run_worker(MPIQ_Comm *world)
{
    uint8_t *task_block = (uint8_t *)calloc(MAX_TASK_BYTES, 1);
    sample_block_t *result_block =
        (sample_block_t *)calloc(1, sizeof(*result_block));
    MPIQ_Rank root;
    int round;
    int rc = MPIQ_SUCCESS;

    (void)MPIQ_Comm_index_to_rank(world, 0, &root);
    if (task_block == NULL || result_block == NULL) {
        free(task_block);
        free(result_block);
        return 1;
    }
    for (round = 0; round < g_rounds; round++) {
        uint64_t task_len = 0;
        double compute_started;
        double compute_finished;
        rc = MPIQ_Bcast(&task_len, sizeof(task_len), MPIQ_BYTES, root,
                        world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling worker: task-length bcast failed: "
                            "%s\n", MPIQ_Error_string(rc));
            break;
        }
        if (task_len == 0 || task_len > MAX_TASK_BYTES) {
            fprintf(stderr, "sampling worker: invalid task length %llu\n",
                    (unsigned long long)task_len);
            rc = MPIQ_ERR_PROTOCOL;
            break;
        }
        rc = MPIQ_Bcast(task_block, (size_t)task_len, MPIQ_BYTES, root,
                        world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling worker: task bcast failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        compute_started = now_ms();
        rc = execute_task_block(world, task_block, task_len, result_block);
        compute_finished = now_ms();
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling worker: execute failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        rc = MPIQ_Gather(result_block, sizeof(*result_block), MPIQ_BYTES,
                         NULL, 0, MPIQ_BYTES, root, world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "sampling worker: gather failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
        emit_line("sampling worker phase round=%d compute_ms=%.6f "
                  "compute_end_ms=%.6f\n",
                  round, compute_finished - compute_started, compute_finished);
    }
    free(task_block);
    free(result_block);
    return rc == MPIQ_SUCCESS ? 0 : 1;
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

    load_environment();
    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        return 1;
    }
    world = MPIQ_Comm_world();
    rc = create_active_comm(world, &active, &is_active);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "sampling active communicator failed: %s\n",
                MPIQ_Error_string(rc));
        (void)MPIQ_Abort(rc);
        return 1;
    }
    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "sampling start barrier failed: %s\n",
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
            fprintf(stderr, "sampling shadow stop failed: %s\n",
                    MPIQ_Error_string(rc));
            local_rc = 1;
        }
    }
    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "sampling barrier failed: %s\n",
                MPIQ_Error_string(rc));
        local_rc = 1;
    }
    if (is_active && active != NULL && active != world) {
        (void)MPIQ_Comm_free(active);
    }
    rc = MPIQ_Finalize();
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "sampling finalize failed: %s\n",
                MPIQ_Error_string(rc));
        local_rc = 1;
    }
    return local_rc;
}
