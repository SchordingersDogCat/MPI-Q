# Security Policy

## Supported versions

The current source line is MPI-Q 3.1.x.  Security reports should target the
latest `main` branch or the latest tagged release.

## Reporting a vulnerability

Please do not open a public issue for a suspected vulnerability.

Use GitHub's private vulnerability reporting / Security Advisory feature for
this repository when available.  Include:

- the affected version or commit;
- a minimal reproduction, if possible;
- the configuration, MPI implementation, and platform;
- the expected and observed behavior;
- whether the issue could affect a multi-user or production deployment.

MPI-Q is a research reference implementation.  It is not audited for
production security, isolation, or adversarial multi-tenant deployment.
