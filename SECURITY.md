# Security Policy

## Supported Versions

Security fixes are applied to the `master` branch and included in the next release.

## Reporting a Vulnerability

If you believe you have found a security vulnerability in Shotcut (such as remote code execution, memory corruption / arbitrary write, or information disclosure), please report it privately using [GitHub Private Vulnerability Reporting](https://github.com/mltframework/shotcut/security/advisories/new).

## Out of Scope (Not Security Vulnerabilities)

The following are **not** considered security vulnerabilities and should be reported publicly as regular [GitHub Issues](https://github.com/mltframework/shotcut/issues):

- **Crashes and segmentation faults** (e.g., NULL pointer dereferences, divide-by-zero, assertion failures, or aborts) caused by malformed media or `.mlt` project files, without demonstrated memory corruption, information disclosure, or code execution.
- **Denial of service / resource exhaustion** (e.g., high CPU or memory usage) when processing untrusted media or project files.
- **Issues in third-party dependencies** (such as MLT, FFmpeg, Qt, Frei0r, or libxml2), which should be reported upstream to those projects.
