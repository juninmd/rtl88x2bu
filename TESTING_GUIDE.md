# Automated Testing for Kernel Module

## Status
This project is a Linux kernel driver. The C driver itself is verified
by build + isolated-host load checks; the security/build tooling in
`tools/` (checksum manifest, SBOM, build guards) has real unit tests.

## Test Approach

### 1. Unit tests (tooling)
```bash
python3 -m unittest discover -s tests -v
```
Covers manifest tamper/missing/extra-file detection, dependency
pinning, SBOM rendering, Secure Boot/signature parsing, build guards
(root-build refusal, checksum-gated install/load, isolated-hardware
requirement), and repository guards (no privileged builds in docs,
scripts, Dockerfile, or K8s manifests).

### 2. Automated CI Job Steps
A Kubernetes Job (see `deploy/k8s/`) runs **build-only, unprivileged**:

1.  **Integrity + build verification:**
    ```bash
    ./build-ci.sh
    ```
    *Check exit code: 0 indicates the source verified and compiled.*
    The Job never installs via DKMS and never loads the module.

2.  **Quality gate:**
    ```bash
    ./scripts/check.sh
    ```
    Manifest verification, dependency pinning, SBOM freshness, unit
    tests, and secret/vulnerability scans (gitleaks/trivy/grype when
    available).

3.  **Success criteria (CI):**
    - Scripts complete without errors.
    - The `.ko` artifact and its SHA-256 checksum are produced.
    - `sbom.cdx.json` is emitted.

### 3. Hardware/load verification (isolated hosts only)
Loading a kernel module is a hardware-facing, host-kernel operation.
Run it only on a disposable, dedicated test host/VM (or a
tainted/dedicated test node) — never on production or shared cluster
resources:

```bash
RTL88X2BU_HW_TEST=1 RTL88X2BU_ISOLATED_ENV=1 ./build.sh --load
lsmod | grep 88x2bu
```

Success criteria: module appears in `lsmod` output and the network
interface becomes operational on the test adapter.

### Manual Testing Requirements
Because this is kernel space code running on hardware:
- Testing requires physical access to a machine with the DWA-182 adapter.
- Network connectivity and speed tests.
- Power management and suspend/resume functionality.

### Security Scanning
The repository includes a `.gitleaks.toml` configuration. As part of the CI Job, run:
```bash
gitleaks protect --config .gitleaks.toml
```
This checks for leaked secrets/keys in the git history and source code.
`scripts/check.sh` also scans `sbom.cdx.json` with trivy/grype when
available.

## Conclusion
Kernel-driver behaviour is gated by the unprivileged build plus
isolated-host load verification above; all new security tooling logic
is covered by unit tests in `tests/`.
