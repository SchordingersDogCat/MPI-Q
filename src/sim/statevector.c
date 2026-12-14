/*
 * MPI-Q built-in statevector simulator.
 *
 * The simulator uses a little-endian qubit mapping: basis-state index bit q
 * corresponds to qubit q.  Measurement gates are treated as terminal
 * markers; the final state is sampled in the computational basis.  This is
 * sufficient for the distributed sampling and variational workloads shipped
 * with the library.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "../circuit_internal.h"

#include <complex.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static _Atomic uint32_t g_sim_max_qubits = MPIQ_SIM_DEFAULT_MAX_QUBITS;
static _Atomic uint64_t g_sim_seed = 0;
static _Atomic uint64_t g_sim_stream_id = 0;

/* ------------------------------------------------------------------------- */
/* Configuration                                                             */
/* ------------------------------------------------------------------------- */

int MPIQ_Sim_set_limits(uint32_t max_qubits)
{
    if (max_qubits == 0 || max_qubits > MPIQ_SIM_HARD_MAX_QUBITS) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "simulator max_qubits must be in 1..%u",
                              MPIQ_SIM_HARD_MAX_QUBITS);
    }
    atomic_store(&g_sim_max_qubits, max_qubits);
    return MPIQ_SUCCESS;
}

uint32_t MPIQ_Sim_max_qubits(void)
{
    return atomic_load(&g_sim_max_qubits);
}

int MPIQ_Sim_set_seed(uint64_t seed)
{
    atomic_store(&g_sim_seed, seed);
    return MPIQ_SUCCESS;
}

uint64_t MPIQ_Sim_seed(void)
{
    return atomic_load(&g_sim_seed);
}

int MPIQ_Sim_set_stream_id(uint64_t stream_id)
{
    atomic_store(&g_sim_stream_id, stream_id);
    return MPIQ_SUCCESS;
}

uint64_t MPIQ_Sim_stream_id(void)
{
    return atomic_load(&g_sim_stream_id);
}

/* ------------------------------------------------------------------------- */
/* RNG (splitmix64)                                                          */
/* ------------------------------------------------------------------------- */

static uint64_t splitmix64(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static double rng_unit(uint64_t *state)
{
    uint64_t v = splitmix64(state);
    return (double)(v >> 11) * (1.0 / 9007199254740992.0);
}

/* ------------------------------------------------------------------------- */
/* Statevector operations                                                    */
/* ------------------------------------------------------------------------- */

static void apply_single_qubit(double complex *state, uint32_t n_qubits,
                               uint32_t q, double complex m00,
                               double complex m01, double complex m10,
                               double complex m11)
{
    size_t dim = (size_t)1 << n_qubits;
    size_t bit = (size_t)1 << q;
    size_t base;
    size_t off;
    size_t step = bit << 1;

    for (base = 0; base < dim; base += step) {
        for (off = 0; off < bit; off++) {
            size_t i0 = base + off;
            size_t i1 = i0 + bit;
            double complex a = state[i0];
            double complex b = state[i1];
            state[i0] = m00 * a + m01 * b;
            state[i1] = m10 * a + m11 * b;
        }
    }
}

static void apply_cnot(double complex *state, uint32_t n_qubits,
                       uint32_t control, uint32_t target)
{
    size_t dim = (size_t)1 << n_qubits;
    size_t cmask = (size_t)1 << control;
    size_t tmask = (size_t)1 << target;
    size_t i;

    for (i = 0; i < dim; i++) {
        if ((i & cmask) != 0 && (i & tmask) == 0) {
            size_t j = i | tmask;
            double complex tmp = state[i];
            state[i] = state[j];
            state[j] = tmp;
        }
    }
}

static void apply_cz(double complex *state, uint32_t n_qubits,
                     uint32_t control, uint32_t target)
{
    size_t dim = (size_t)1 << n_qubits;
    size_t mask = ((size_t)1 << control) | ((size_t)1 << target);
    size_t i;

    for (i = 0; i < dim; i++) {
        if ((i & mask) == mask) {
            state[i] = -state[i];
        }
    }
}

static void apply_swap(double complex *state, uint32_t n_qubits,
                       uint32_t a, uint32_t b)
{
    size_t dim = (size_t)1 << n_qubits;
    size_t amask = (size_t)1 << a;
    size_t bmask = (size_t)1 << b;
    size_t i;

    for (i = 0; i < dim; i++) {
        int abit = (i & amask) != 0;
        int bbit = (i & bmask) != 0;
        if (abit == 0 && bbit == 1) {
            size_t j = (i & ~bmask) | amask;
            double complex tmp = state[i];
            state[i] = state[j];
            state[j] = tmp;
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Expectation values                                                        */
/* ------------------------------------------------------------------------- */

static double pauli_expectation(const double complex *state, uint32_t n_qubits,
                                const char *pauli)
{
    size_t dim = (size_t)1 << n_qubits;
    size_t flip_mask = 0;
    size_t phase_mask = 0;
    uint32_t n_y = 0;
    uint32_t q;
    double complex sum = 0.0;
    double complex i_pow[4] = { 1.0, I, -1.0, -I };
    size_t j;

    for (q = 0; q < n_qubits; q++) {
        char ch = pauli[q];
        if (ch == 'X') {
            flip_mask |= (size_t)1 << q;
        } else if (ch == 'Y') {
            flip_mask |= (size_t)1 << q;
            phase_mask |= (size_t)1 << q;
            n_y++;
        } else if (ch == 'Z') {
            phase_mask |= (size_t)1 << q;
        } else if (ch != 'I') {
            return NAN;
        }
    }
    for (j = 0; j < dim; j++) {
        size_t j2 = j ^ flip_mask;
        unsigned parity = (unsigned)__builtin_popcountll(
            (unsigned long long)(j & phase_mask));
        double sign = (parity & 1u) ? -1.0 : 1.0;
        double complex phase = sign * i_pow[n_y & 3u];
        sum += conj(state[j]) * phase * state[j2];
    }
    return creal(sum);
}

/* ------------------------------------------------------------------------- */
/* Measurement sampling                                                      */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint64_t *keys;
    uint64_t *values;
    size_t cap;
    size_t used;
} count_table_t;

static int count_table_init(count_table_t *t, size_t cap)
{
    size_t n = 16;
    while (n < cap && n < ((size_t)1 << 30)) {
        n <<= 1;
    }
    t->keys = (uint64_t *)malloc(n * sizeof(uint64_t));
    t->values = (uint64_t *)calloc(n, sizeof(uint64_t));
    if (t->keys == NULL || t->values == NULL) {
        free(t->keys);
        free(t->values);
        t->keys = NULL;
        t->values = NULL;
        return MPIQ_ERR_NOMEM;
    }
    for (size_t i = 0; i < n; i++) {
        t->keys[i] = UINT64_MAX;
    }
    t->cap = n;
    t->used = 0;
    return MPIQ_SUCCESS;
}

static void count_table_free(count_table_t *t)
{
    free(t->keys);
    free(t->values);
    t->keys = NULL;
    t->values = NULL;
    t->cap = 0;
    t->used = 0;
}

static int count_table_add(count_table_t *t, uint64_t key)
{
    size_t mask = t->cap - 1;
    size_t pos = (size_t)(key * 11400714819323198485ULL) & mask;
    size_t probes = 0;

    while (t->keys[pos] != UINT64_MAX) {
        if (t->keys[pos] == key) {
            t->values[pos]++;
            return MPIQ_SUCCESS;
        }
        pos = (pos + 1) & mask;
        probes++;
        if (probes >= t->cap) {
            return MPIQ_ERR_OVERFLOW;
        }
    }
    t->keys[pos] = key;
    t->values[pos] = 1;
    t->used++;
    return MPIQ_SUCCESS;
}

static int cmp_count(const void *a, const void *b)
{
    const mpiq_count_t *ca = (const mpiq_count_t *)a;
    const mpiq_count_t *cb = (const mpiq_count_t *)b;
    if (ca->bitstring < cb->bitstring) {
        return -1;
    }
    if (ca->bitstring > cb->bitstring) {
        return 1;
    }
    return 0;
}

static int sample_counts(const double complex *state, uint32_t n_qubits,
                         uint64_t shots, uint64_t seed, MPIQ_Result *result)
{
    size_t dim = (size_t)1 << n_qubits;
    double *cdf;
    double total = 0.0;
    uint64_t rng = seed;
    count_table_t table;
    size_t i;
    mpiq_count_t *entries = NULL;
    uint64_t n_entries = 0;
    int rc;

    cdf = (double *)malloc(dim * sizeof(double));
    if (cdf == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "cannot allocate sampling CDF");
    }
    for (i = 0; i < dim; i++) {
        double p = creal(state[i] * conj(state[i]));
        if (!isfinite(p) || p < 0.0) {
            free(cdf);
            return mpiq_set_error(MPIQ_ERR_STATE,
                                  "statevector has invalid probability");
        }
        total += p;
        cdf[i] = total;
    }
    if (!(total > 0.0) || !isfinite(total)) {
        free(cdf);
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "statevector has zero or invalid norm");
    }
    rc = count_table_init(&table, (size_t)shots);
    if (rc != MPIQ_SUCCESS) {
        free(cdf);
        return mpiq_set_error(rc, "cannot allocate count table");
    }
    for (uint64_t s = 0; s < shots; s++) {
        double u = rng_unit(&rng) * total;
        size_t lo = 0;
        size_t hi = dim;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (cdf[mid] < u) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        if (lo >= dim) {
            lo = dim - 1;
        }
        rc = count_table_add(&table, (uint64_t)lo);
        if (rc != MPIQ_SUCCESS) {
            count_table_free(&table);
            free(cdf);
            return mpiq_set_error(rc, "count table overflow");
        }
    }
    entries = (mpiq_count_t *)malloc(table.used * sizeof(*entries));
    if (entries == NULL && table.used > 0) {
        count_table_free(&table);
        free(cdf);
        return mpiq_set_error(MPIQ_ERR_NOMEM,
                              "cannot allocate count entries");
    }
    for (i = 0; i < table.cap; i++) {
        if (table.keys[i] != UINT64_MAX) {
            entries[n_entries].bitstring = table.keys[i];
            entries[n_entries].count = table.values[i];
            n_entries++;
        }
    }
    qsort(entries, (size_t)n_entries, sizeof(*entries), cmp_count);
    for (i = 0; i < (size_t)n_entries; i++) {
        rc = MPIQ_Result_add_count(result, entries[i].bitstring,
                                   entries[i].count);
        if (rc != MPIQ_SUCCESS) {
            free(entries);
            count_table_free(&table);
            free(cdf);
            return rc;
        }
    }
    free(entries);
    count_table_free(&table);
    free(cdf);
    MPIQ_Result_set_n_shots(result, shots);
    return MPIQ_SUCCESS;
}

/* ------------------------------------------------------------------------- */
/* Public execution                                                          */
/* ------------------------------------------------------------------------- */

static int prepare_state(const MPIQ_Circuit *circuit,
                         double complex **out_state,
                         uint32_t *out_n_qubits)
{
    uint32_t n_qubits;
    size_t dim;
    double complex *state;
    uint32_t i;
    uint32_t max_qubits;
    char err[128];
    int rc;

    if (circuit == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "circuit is NULL");
    }
    rc = mpiq_circuit_validate(circuit, err, sizeof(err));
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(rc, "invalid circuit: %s", err);
    }
    max_qubits = atomic_load(&g_sim_max_qubits);
    if (circuit->n_qubits > max_qubits) {
        return mpiq_set_error(MPIQ_ERR_UNSUPPORTED,
                              "circuit needs %u qubits but simulator limit "
                              "is %u", circuit->n_qubits, max_qubits);
    }
    n_qubits = circuit->n_qubits;
    dim = (size_t)1 << n_qubits;
    state = (double complex *)calloc(dim, sizeof(*state));
    if (state == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM,
                              "cannot allocate statevector of %zu amplitudes",
                              dim);
    }
    state[0] = 1.0;

    for (i = 0; i < circuit->n_gates; i++) {
        const mpiq_gate_t *g = &circuit->gates[i];
        switch (g->type) {
        case MPIQ_GATE_H: {
            double s = 1.0 / sqrt(2.0);
            apply_single_qubit(state, n_qubits, g->target, s, s, s, -s);
            break;
        }
        case MPIQ_GATE_X:
            apply_single_qubit(state, n_qubits, g->target, 0.0, 1.0, 1.0,
                               0.0);
            break;
        case MPIQ_GATE_Y:
            apply_single_qubit(state, n_qubits, g->target, 0.0, -I, I, 0.0);
            break;
        case MPIQ_GATE_Z:
            apply_single_qubit(state, n_qubits, g->target, 1.0, 0.0, 0.0,
                               -1.0);
            break;
        case MPIQ_GATE_S:
            apply_single_qubit(state, n_qubits, g->target, 1.0, 0.0, 0.0,
                               I);
            break;
        case MPIQ_GATE_T:
            apply_single_qubit(state, n_qubits, g->target, 1.0, 0.0, 0.0,
                               cexp(I * M_PI / 4.0));
            break;
        case MPIQ_GATE_RX: {
            double c = cos(g->param / 2.0);
            double s = sin(g->param / 2.0);
            apply_single_qubit(state, n_qubits, g->target, c, -I * s,
                               -I * s, c);
            break;
        }
        case MPIQ_GATE_RY: {
            double c = cos(g->param / 2.0);
            double s = sin(g->param / 2.0);
            apply_single_qubit(state, n_qubits, g->target, c, -s, s, c);
            break;
        }
        case MPIQ_GATE_RZ: {
            double c = cos(g->param / 2.0);
            double s = sin(g->param / 2.0);
            apply_single_qubit(state, n_qubits, g->target, c - I * s, 0.0,
                               0.0, c + I * s);
            break;
        }
        case MPIQ_GATE_CNOT:
            apply_cnot(state, n_qubits, g->control, g->target);
            break;
        case MPIQ_GATE_CZ:
            apply_cz(state, n_qubits, g->control, g->target);
            break;
        case MPIQ_GATE_SWAP:
            apply_swap(state, n_qubits, g->control, g->target);
            break;
        case MPIQ_GATE_MEASURE:
            /* Terminal measurement marker: sampling happens separately. */
            break;
        default:
            free(state);
            return mpiq_set_error(MPIQ_ERR_UNSUPPORTED,
                                  "unsupported gate type %u", g->type);
        }
    }

    *out_state = state;
    *out_n_qubits = n_qubits;
    return MPIQ_SUCCESS;
}

int MPIQ_Sim_execute(const MPIQ_Circuit *circuit, MPIQ_Result *result)
{
    uint32_t n_qubits;
    double complex *state;
    uint32_t i;
    int rc;

    if (circuit == NULL || result == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "circuit or result is NULL");
    }
    rc = prepare_state(circuit, &state, &n_qubits);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }

    /* Reset the result for a fresh execution. */
    result->status = MPIQ_SUCCESS;
    result->n_exp = 0;
    result->n_counts = 0;
    result->n_shots = 0;

    for (i = 0; i < circuit->n_pauli; i++) {
        double value = pauli_expectation(state, n_qubits,
                                         circuit->pauli[i].pauli);
        if (!isfinite(value)) {
            free(state);
            return mpiq_set_error(MPIQ_ERR_STATE,
                                  "non-finite expectation value");
        }
        rc = MPIQ_Result_add_expectation(result, value);
        if (rc != MPIQ_SUCCESS) {
            free(state);
            return rc;
        }
    }
    if (circuit->shots > 0) {
        uint64_t seed = atomic_load(&g_sim_seed);
        uint64_t stream = atomic_load(&g_sim_stream_id);
        if (seed == 0) {
            seed = 0x123456789ABCDEF0ULL;
        }
        seed ^= stream * 0x9E3779B97F4A7C15ULL;
        seed ^= result->task_id * 0xD1B54A32D192ED03ULL;
        seed ^= 0xD1B54A32D192ED03ULL;
        rc = sample_counts(state, n_qubits, circuit->shots, seed, result);
        if (rc != MPIQ_SUCCESS) {
            free(state);
            return rc;
        }
    }
    free(state);
    return MPIQ_SUCCESS;
}

int MPIQ_Sim_ghz_fidelity(const MPIQ_Circuit *circuit, double *fidelity)
{
    double complex *state;
    uint32_t n_qubits;
    size_t dim;
    size_t i;
    double norm = 0.0;
    double complex inner;
    int rc;

    if (circuit == NULL || fidelity == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "circuit or fidelity output is NULL");
    }
    rc = prepare_state(circuit, &state, &n_qubits);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    dim = (size_t)1 << n_qubits;
    for (i = 0; i < dim; i++) {
        norm += creal(state[i] * conj(state[i]));
    }
    if (!(norm > 0.0) || !isfinite(norm)) {
        free(state);
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "statevector has zero or invalid norm");
    }
    inner = (state[0] + state[dim - 1]) / sqrt(2.0);
    *fidelity = creal(inner * conj(inner)) / norm;
    free(state);
    return MPIQ_SUCCESS;
}
