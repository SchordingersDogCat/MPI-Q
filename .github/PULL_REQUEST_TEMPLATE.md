## Summary

Describe the change and the problem it solves.

## Validation

- [ ] `./scripts/build_local.sh build-cmake`
- [ ] `ctest --test-dir build-cmake --output-on-failure`
- [ ] Documentation updated if the public API or configuration changed
- [ ] Evaluation data/manifests updated if reporting changed
- [ ] No build directories, virtual environments, or generated objects added

## Scope

- [ ] MPI remains the communication substrate; no new transport was introduced.
- [ ] Claims are limited to the evidence in the repository.
