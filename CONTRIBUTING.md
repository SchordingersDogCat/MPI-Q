# Contributing to MPI-Q

Thank you for your interest in MPI-Q.  This document describes the basic
workflow for reporting issues and submitting changes.

## Before you start

- Search existing issues and pull requests before opening a new one.
- For a substantial feature or API change, open an issue first so the design
  can be discussed before implementation.
- Security issues should follow [`SECURITY.md`](SECURITY.md), not the public
  issue tracker.

## Development setup

Requirements are listed in [`README.md`](README.md).  A typical local setup is:

```sh
./scripts/build_local.sh build-cmake
ctest --test-dir build-cmake --output-on-failure
```

The test suite exercises both lifecycle modes, hybrid communicators,
point-to-point operations, collectives, backend switching, the mock device,
and the device-plugin test adapter.

## Pull requests

Please keep pull requests focused and include:

- a clear description of the problem and the chosen approach;
- the tests you ran and their result;
- documentation updates when the public API or configuration changes;
- source-data or manifest updates when evaluation data changes.

For code changes:

- use C11 and the existing public API conventions;
- match the surrounding style and error/status handling;
- keep MPI-Q a thin hybrid layer over MPI; do not introduce a separate
  transport or a new MPI implementation;
- do not commit build directories, virtual environments, or generated object
  files.

For evaluation changes:

- preserve the fixed-occupancy protocol where applicable;
- regenerate the corresponding files under `evaluation/` and `results/`;
- update `evaluation/README.md` if the reporting format changes;
- do not report single-host results as multi-host or physical-QPU results.

## Commit messages

Use short imperative subjects, for example:

```text
Add optional Qiskit Aer simulator-adapter checks
Fix active-communicator rank translation
Document the embedded initialization path
```

## License

By contributing, you agree that your contributions are licensed under the
repository's GPL-3.0-only license.
