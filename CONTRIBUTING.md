# Contributing to rtl88x2bu

## Build Process
This project is a Linux kernel driver. Compilation is **unprivileged**;
privilege is used only for the verified DKMS install/load steps
(see `SECURITY.md`).

1.  **Prerequisites:** Install pinned build dependencies (see
    `dependencies.lock`) on the host system:
    ```bash
    sudo apt-get install build-essential dkms git
    ```
2.  **Clone, verify, build (unprivileged):**
    ```bash
    git clone https://github.com/juninmd/rtl88x2bu.git
    cd rtl88x2bu
    ./verify.sh        # SHA-256 integrity check of the source tree
    ./build.sh         # compiles as your user; refuses to run as root
    ```
3.  **Install/load (target host only, after verification):**
    ```bash
    ./build.sh --install
    RTL88X2BU_HW_TEST=1 RTL88X2BU_ISOLATED_ENV=1 ./build.sh --load
    ```
    The second line requires an isolated, disposable test host —
    hardware tests never run on production/shared machines.

## Continuous Integration (CI/CD)
**NOTE: GitHub Actions workflows are PROHIBITED by the execution policy.**
Periodic or event-driven execution must be managed by the central cluster orchestrator (e.g., Kubernetes Job).

The CI Job (`deploy/k8s/build-job.yaml`) runs the build **build-only
and unprivileged**: non-root user, no privilege escalation, dropped
capabilities, read-only root filesystem, no service-account token,
no DKMS install and no module load inside the container.

**CI Job Command:**
```bash
./build-ci.sh
```

## Testing
1.  **Unit tests (tooling):** `python3 -m unittest discover -s tests`
    covers checksum manifests, SBOM/dependency pinning, and the
    build/install guards in `tools/`.
2.  **Build Verification:** `./build.sh` (or `./build-ci.sh` in CI)
    without errors, plus `./verify.sh` and `./scripts/check.sh`.
3.  **Load Verification (isolated host only):** `./build.sh --load`
    and verify module load status via `lsmod`.
4.  **Functional Testing:** Connectivity/functionality on the target
    hardware, on an isolated test host/VM only.

## Quality Gates & Deployment
*   **Security Scanning:** Run `./scripts/check.sh` (gitleaks per
    `.gitleaks.toml`, shellcheck, and trivy/grype SBOM vulnerability
    scan when available; set `REQUIRE_EXTERNAL_SCANNERS=1` to fail
    when a scanner is missing).
*   **Supply chain:** Dependencies are pinned in `dependencies.lock`;
    `sbom.cdx.json` must be regenerated when they change
    (`python3 -m tools.supply_chain sbom --output sbom.cdx.json`).
    Container images must be pinned by digest.
*   **Deployment:** Automated deployment to staging on PR merge is
    **NOT** supported via GitHub Actions. Cluster changes ship via a
    reviewed GitOps PR applying `deploy/k8s/` (least-privilege RBAC:
    only `rtl88x2bu-deployers` may create build Jobs; actions are
    audit-logged). Host install stays a verified admin step.
*   **Production Approval:** Manual approval is required for production deployment.

## Conventions
- All code, identifiers, and comments must be in English.
- Use **Conventional Commits** for version bumps and changelogs.
- Regenerate `SHA256SUMS` and `sbom.cdx.json` when sources/dependencies
  change (`python3 -m tools.manifest generate > SHA256SUMS`).
