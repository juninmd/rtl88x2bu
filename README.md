# Instalação

## Adaptador WiFi D-Link, AC1200, Dual-Band, 5GHz 802.11ac, USB 3.0 - DWA-182 (LINUX)

Confere se é esse o aparelho
```bash
lsusb -v -d 0bda:b812
```

Instala o básico (versões pinadas em `dependencies.lock`)
```bash
sudo apt-get install build-essential dkms git
```

Clona esse repositório
```bash
git clone https://github.com/juninmd/rtl88x2bu.git
cd rtl88x2bu
```

Verifica a integridade do código-fonte **antes** de compilar/instalar
(checksums SHA-256; publicação/GPG e Secure Boot em `SECURITY.md`)
```bash
./verify.sh
```

Compila **sem privilégios** — nunca compile como root
```bash
./build.sh
```

Instala via DKMS (o sudo é usado só nos passos de rsync/dkms, e somente
após a verificação de checksums) e carrega o módulo
```bash
./build.sh --install
RTL88X2BU_HW_TEST=1 RTL88X2BU_ISOLATED_ENV=1 ./build.sh --load
```
E é isso, tá com a internet ON

> **Secure Boot:** com Secure Boot habilitado o kernel rejeita módulos
> não assinados. Assine o módulo e inscreva uma chave MOK — não
> desabilite o Secure Boot. Passo a passo em `SECURITY.md` §4.
> **Testes de hardware:** só em host/VM de teste isolado e descartável,
> nunca em produção ou host compartilhado (`SECURITY.md` §6).

Créditos:
https://www.youtube.com/watch?v=NGbaeZqZoc8&list=LL&index=1&t=79s

---

# CI/CD Pipeline

> **IMPORTANT:** GitHub Actions are **PROHIBITED** by the execution policy.
> All automated builds and deployments must be triggered via the central
> Kubernetes orchestrator (Job), not GitHub Actions.
> `on: schedule:` and `cron:` triggers are strictly forbidden.

## CI/CD Stages (Executed via K8s Job)

The pipeline runs as a **build-only, unprivileged** Kubernetes Job
(`deploy/k8s/build-job.yaml`): non-root user, no privilege escalation,
dropped capabilities, read-only root filesystem, no mounted service
account token, and no DKMS install or module load inside the cluster.
The privileged install/load steps happen separately on the target
host, only after checksum verification (`./build.sh --install`).

### 1. Build Stage
Compiles the kernel module and emits the artifact checksums + SBOM.

```bash
./build-ci.sh
```

### 2. Test Stage
Verification of build and integrity (module load is **not** done here).

1.  Execute the build command above.
2.  Run integrity + unit checks: `./scripts/check.sh`
    (manifest verification, dependency pinning, SBOM freshness,
    unit tests, secret/vulnerability scans when scanners are present).
3.  (Hardware dependent, isolated host only) Load the module with
    `./build.sh --load` and verify `lsmod | grep 88x2bu`.

### 3. Deployment Strategy
- **Staging/Production:** Changes ship through a reviewed GitOps PR
  applying `deploy/k8s/` (RBAC: only the `rtl88x2bu-deployers` group
  may create build Jobs; all actions are audit-logged). No ad-hoc
  manual `kubectl apply` edits to live objects; Job specs are
  immutable (recreate to change).
- **Production approval:** Manual approval of the GitOps PR required.
  No automated schedule triggers.

### 4. Rollback Capability
Rebuild the previous release tag, then on the host reinstall it with
DKMS (`dkms remove rtl88x2bu/<version>` for the bad one) and verify
with `lsmod` / `modinfo`.

### 5. Health Checks
After `./build.sh --load` on the isolated test host, verify:
```bash
lsmod | grep 88x2bu
ip link show
```

### 6. Notifications
- Build status updates are tracked via the K8s Job status.
- Failure alerts can be configured via the cluster's monitoring stack
  (Prometheus/Alertmanager).

## Quality Gates

- **Source integrity:** `./verify.sh` (SHA-256 manifest) must pass
  before any privileged step.
- **Linting/Security:** Run `scripts/check.sh`; it runs `gitleaks`
  (`gitleaks protect --config .gitleaks.toml`) and shellcheck when
  present, and fails if `REQUIRE_EXTERNAL_SCANNERS=1` without them.
- **Dependency Vulnerabilities:** `sbom.cdx.json` (CycloneDX, from the
  pinned `dependencies.lock`) is scanned with trivy/grype when a
  scanner is available; image refs must be pinned by digest.
- **Unit tests:** `python3 -m unittest discover -s tests` covers the
  manifest/SBOM/guard tooling in `tools/`.
- **Code Formatting:** Adhere to standard C formatting conventions.
- **Build Time:** Target < 10 minutes for unprivileged `make` + DKMS
  `build` on a suitable host.

## Documentation

- **SECURITY.md:** integrity verification, signing/Secure Boot, SBOM,
  RBAC guardrails, and isolated hardware testing.
- **Environment Variables:** Refer to `dkms.conf` and `Makefile` for build
  configuration variables (CONFIG_RTL8822B, etc.).
- **Contributing:** See `CONTRIBUTING.md` for full guidelines.

## Badges

*(Note: Actual badge images cannot be generated here. Placeholders are documented.)

[![Build Status](<placeholder-badges-url>)](<placeholder-badges-url>)
