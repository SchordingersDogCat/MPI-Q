# MPI-Q architecture

## Positioning

MPI-Q is an MPI-based hybrid programming model for classical–quantum
applications.  It does not implement a transport, a wire protocol, or a
replacement for MPI.  MPI-Q adds the following hybrid-layer concepts to an
ordinary MPI communicator:

- classical and quantum participants in one communicator;
- a stable qrank for each quantum worker and a communicator-local id for each
  classical participant;
- point-to-point, nonblocking, collective, barrier, split, and group
  operations whose roots and peers can be addressed with hybrid ranks;
- a task/result path for quantum work; and
- a backend interface that maps tasks to a simulator class (statevector or
  Qiskit Aer), a protocol-level mock device, or a device-plugin QPU adapter
  (validated by a test adapter in this artifact); a vendor adapter would
  target physical control electronics.  The CPU is the classical controller's
  execution resource, not an `MPIQ_BackendOps` quantum backend.

MPI executes every message and collective.  MPI-Q's implementation overhead is
the rank/type/task translation around those MPI calls; it is evaluated as such
rather than as a faster MPI transport.

## Lifecycle

MPI-Q has two initialization modes with deliberately different ownership
semantics.

### MPI-Q-owned lifetime

```c
int main(int argc, char **argv)
{
    MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    MPIQ_Comm *world = MPIQ_Comm_world();
    /* ... */
    MPIQ_Finalize();
}
```

`MPIQ_Init` is collective over `MPI_COMM_WORLD`.  If MPI is uninitialized,
MPI-Q calls `MPI_Init_thread` and `MPIQ_Finalize` calls `MPI_Finalize`.  If MPI
is already initialized by the application, MPI-Q attaches without taking
ownership and `MPIQ_Finalize` leaves MPI initialized.  All ranks in the world
must call `MPIQ_Init`.

### Caller-owned lifetime

```c
MPI_Init(&argc, &argv);
MPI_Comm_split(MPI_COMM_WORLD, color, rank, &sub);
MPIQ_Init_mpi(sub, MPIQ_BACKEND_DEFAULT, "config.json");
/* ... */
MPIQ_Finalize();
MPI_Comm_free(&sub);
MPI_Finalize();
```

`MPIQ_Init_mpi` requires an initialized MPI process.  It duplicates the supplied
communicator, treats it as the MPI-Q instance world, and never calls
`MPI_Init` or `MPI_Finalize`.  Participant indices in the configuration refer
to ranks in that communicator, not to ranks in `MPI_COMM_WORLD`.  Every rank
in the communicator must call it; ranks outside do not participate.

`MPIQ_Comm_mpi()` exposes the underlying MPI communicator for applications
that need to mix MPI-Q with direct MPI calls.  The handle is borrowed and must
not be freed by the application.

## Hybrid ranks

Each quantum process receives a qrank at initialization.  Qranks are unique in
the instance world and remain stable in communicators derived from it.  A
classical participant is addressed by its local index in the communicator.
`MPIQ_Rank` therefore has two domains:

| Kind | Id | Resolution |
|---|---|---|
| `MPIQ_RANK_CLASSICAL` | communicator-local index | participant table at that index must be classical |
| `MPIQ_RANK_QUANTUM` | qrank | search the participant table for that qrank |
| `MPIQ_RANK_ANY` | -1 | wildcard receive only |

`MPIQ_Comm_index_to_rank` returns the hybrid rank for a local index.  A status
received with `MPIQ_ANY_SOURCE` is translated back to the same representation.

## Communicators

`MPIQ_Comm` owns an `MPI_Comm` duplicate and an immutable participant table
with one entry per communicator-local index.  The table stores the participant
kind and qrank.  It is built with one `MPI_Allgather` and a validation
reduction when the communicator is created.

- `MPIQ_Comm_split` uses `MPI_Comm_split`; a negative color excludes the
  process and produces `MPIQ_COMM_NULL`.
- `MPIQ_Comm_create_group` uses `MPI_Comm_create_group` over the listed parent
  ranks.  A rank not in the list returns `MPIQ_COMM_NULL`; listed ranks must
  all call it with the same list.
- Subcommunicators are reference-counted so an outstanding nonblocking request
  keeps its communicator alive until the request is freed.

Collective operations require every member of the communicator to call them.
Point-to-point operations accept `MPIQ_ANY_SOURCE` and `MPIQ_ANY_TAG` on
receives.  Opaque types (`MPIQ_TASK`, `MPIQ_RESULT`, `MPIQ_BYTES`, and so on)
are exchanged as MPI byte payloads; typed values use fixed-size MPI datatypes.

## Task and result path

A task carries either an `MPIQ_Circuit` or an `MPIQ_Waveform`.  Tasks and
results have versioned, length-delimited serialization envelopes.  A typical
controller/worker exchange is:

1. controller serializes a task and sends it to a quantum qrank;
2. worker deserializes the task, allocates a result, and calls the selected
   backend;
3. worker serializes the result and sends it back to the classical controller.

The application chooses the task distribution and result aggregation.  The
examples use broadcast/gather for sampling and nonblocking point-to-point for
distributed VQE term evaluation.  MPI-Q does not impose a scheduler or a
runtime-owned work queue.

## Backend abstraction

`MPIQ_BackendOps` defines optional initialization, capability reporting,
execution, compilation, calibration, and finalization callbacks.  The built-in
quantum backends are:

- `sim`: the simulator class, currently a statevector engine with expectations
  and computational-basis sampling;
- `mock_device`: configurable latency/jitter/bandwidth/error model that can
  execute circuit tasks through the simulator;
- `device`: dynamically loaded QPU-adapter ABI, with a plugin entry point.

The optional `backends/qiskit_aer/` adapter is exposed through the device-plugin
ABI as a simulator-class implementation, not a separate backend category.  The
CPU is not a registered backend: it is the execution resource of the classical
controller, and a classical participant normally uses `none`.  The backend is
selected per participant by `backend` in the configuration or overridden by the
`MPIQ_Init*` argument.

## Configuration

A configuration assigns each rank in the instance world a role, a backend, and
(for quantum participants) a qrank:

```json
{
  "world_size": 4,
  "log_level": "warn",
  "participants": [
    {"rank": 0, "kind": "classical", "backend": "none"},
    {"rank": 1, "kind": "quantum", "qrank": 0, "backend": "sim"},
    {"rank": 2, "kind": "quantum", "qrank": 1, "backend": "sim"},
    {"rank": 3, "kind": "quantum", "qrank": 2, "backend": "sim"}
  ],
  "sim": {"max_qubits": 20, "seed": 1234}
}
```

If no configuration is supplied, rank 0 is classical and the remaining ranks
are quantum workers using the simulator (a one-rank world is a single quantum
simulator).  The `MPIQ_CONFIG` environment variable selects a configuration;
`mpiq.json` in the working directory is the last fallback.

## Scope

The implementation runs on MPI and does not depend on a particular MPI
transport.  The reported evaluation is single-host and uses MPI's shared-memory
path; no multi-host performance claim is made.  Raw OpenMPI calls are a
lower-overhead reference, and a same-algorithm direct-MPI baseline is used to
separate MPI-Q's programming-model overhead from application computation.
QMPI/NetQMPI are related systems, not code dependencies.
