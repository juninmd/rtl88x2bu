# Security policy and secure build/install

A kernel module runs with full kernel privileges. Treat every step
below as part of the product: compile unprivileged, verify integrity
before any privileged step, and never load a module on a shared or
production host for testing.

## Trust model

| Step | Privilege | Where |
|---|---|---|
| Compile (`make`) | unprivileged user only | dev host / K8s build Job |
| Integrity check (`./verify.sh`) | unprivileged | everywhere, before install/load |
| DKMS install / `modprobe` | root, narrowly scoped | target host admin only |
| Hardware functional tests | isolated host/VM only | disposable test machine |

Compiling as root is refused by `build.sh` / `build-ci.sh`: build
systems execute arbitrary code from the tree, so root compilation
would turn a compromised checkout into instant root.

## 1. Verify integrity before building or installing

```bash
git clone https://github.com/juninmd/rtl88x2bu.git
cd rtl88x2bu
git checkout <release-tag>          # pin a reviewed release, not a branch tip
./verify.sh                          # SHA-256 manifest check (SHA256SUMS)
```

`./verify.sh` fails on tampered, missing, or added files. Release
maintainers should additionally sign `SHA256SUMS`:

```bash
gpg --detach-sign --armor SHA256SUMS   # produces SHA256SUMS.asc
gpg --verify SHA256SUMS.asc SHA256SUMS # users: verify before trusting a release
```

## 2. Build (unprivileged)

```bash
./build.sh            # compiles as your user; refuses to run as root
```

CI uses the same path inside a non-root container: `./build-ci.sh`
(build only — no DKMS install, no module load).

## 3. Install and load (privileged, target host only)

```bash
./build.sh --install  # re-verifies SHA256SUMS, then sudo only for rsync/dkms
./build.sh --load     # isolated test hosts only (see section 6)
```

`--install` re-runs verification immediately before escalating, so a
tree modified after the build is not installed silently.
Use `--skip-verify` only to debug a local checkout — never in CI or
production — and expect a loud warning.

## 4. Secure Boot and module signing

With Secure Boot enabled the kernel refuses unsigned modules. Do not
disable Secure Boot; sign the module and enroll a Machine Owner Key
(MOK) instead:

```bash
# One-time: create/enroll a MOK (interactive password prompt)
openssl req -new -x509 -newkey rsa:2048 -keyout MOK.priv -outform DER \
    -out MOK.der -days 36500 -subj "/CN=rtl88x2bu module signing/"
sudo mokutil --import MOK.der   # reboot and enroll at the MOK prompt

# Place MOK.priv/MOK.der where DKMS signs modules
# (/var/lib/dkms/mok.key, /var/lib/dkms/mok.pub for DKMS >= 3), then:
./build.sh --install

modinfo 88x2bu | grep -E 'signer|sig_hash'   # confirm it is signed
```

Tip: `mokutil --sb-state` reports whether Secure Boot is enabled;
`./build.sh --install` prints a signing reminder in that case.
Unsigned out-of-tree modules require enrolling your own MOK — there
is no workaround that keeps Secure Boot's protection.

## 5. Supply chain: pinning, SBOM, vulnerability scanning

- `dependencies.lock` pins every build dependency (exact version or a
  bounded `>=` spec). Floating specs (`latest`, `*`) are rejected by
  `python3 -m tools.supply_chain check-deps dependencies.lock`.
- `sbom.cdx.json` is the CycloneDX SBOM generated from that lock file.
  Regenerate/verify it with:

  ```bash
  python3 -m tools.supply_chain sbom --output sbom.cdx.json
  python3 -m tools.supply_chain sbom --installed   # exact host versions
  ```

- Vulnerability scanning runs against the SBOM when a scanner is
  present (trivy or grype); `scripts/check.sh` wires it into the
  quality gate and fails loudly if `REQUIRE_EXTERNAL_SCANNERS=1` and
  no scanner is available.
- Container/K8s images must be pinned by `@sha256:<digest>`; the
  placeholder digest in `Dockerfile` / `deploy/k8s/build-job.yaml` is
  rejected until an operator pins a real digest
  (`tools.supply_chain.validate_image_ref`).

## 6. Hardware tests: isolation required

Loading a kernel module exercises the host kernel and USB hardware.
Functional tests must run on a disposable, dedicated test host or VM
(or a node tainted/dedicated for hardware testing) — never on
production or shared cluster nodes, and never inside the build Job.

`./build.sh --load` enforces this: it requires both
`RTL88X2BU_HW_TEST=1` and `RTL88X2BU_ISOLATED_ENV=1` on a machine you
own for testing. Module-load success in the build Job is *not* a
test criterion; the Job only proves the module compiles.

## 7. Kubernetes deployment guardrails

Manifests live in `deploy/k8s/` (see that directory's README):

- Dedicated `rtl88x2bu-build` namespace with Pod Security
  `restricted` enforcement.
- Builder ServiceAccount with **no** API permissions; token not
  mounted. Only the `rtl88x2bu-deployers` group may create/inspect
  build Jobs (`rbac.yaml`), and every action is captured by the
  cluster audit log.
- Job pods: `runAsNonRoot`, `allowPrivilegeEscalation: false`,
  `privileged: false`, drop `ALL` capabilities, read-only root
  filesystem, `RuntimeDefault` seccomp, default-deny NetworkPolicy.
- Changes ship through a reviewed GitOps PR and `kubectl apply` of
  the reviewed manifests; Job specs are immutable, so modifications
  require delete + recreate (audit-logged), never ad-hoc edits.
- Rollback: re-run the previous release tag's build and reinstall on
  the host with DKMS (`dkms remove rtl88x2bu/<version>`), then verify
  with `lsmod` / `modinfo`.

## Reporting vulnerabilities

Open a private security advisory on the GitHub repository. Do not
open a public issue for undisclosed kernel-module vulnerabilities.
