# Kubernetes manifests — rtl88x2bu build Job

Build-only deployment. The Job compiles the driver as an
unprivileged user and publishes the `.ko` artifact + SBOM. It never
installs via DKMS, never loads the module, and holds no credentials.
Installing/loading is a separate, checksum-verified host-admin step
(`./build.sh --install` / `--load`, see `SECURITY.md`).

## Apply (via reviewed GitOps PR)

```bash
# 1. Pin the image digest in build-job.yaml (placeholder is rejected).
# 2. Apply the reviewed manifests in this directory:
kubectl apply -f deploy/k8s/namespace.yaml
kubectl apply -f deploy/k8s/rbac.yaml
kubectl apply -f deploy/k8s/networkpolicy.yaml
kubectl apply -f deploy/k8s/build-job.yaml
```

Production changes require review/approval of the GitOps PR; do not
edit live objects ad-hoc. Job specs are immutable — recreate to
change them (delete + apply). All API actions are covered by the
cluster audit log.

## Guardrails

- Namespace `rtl88x2bu-build`, Pod Security `restricted`.
- Builder SA: no API permissions, token unmounted
  (`automountServiceAccountToken: false`).
- Only group `rtl88x2bu-deployers` may create/inspect Jobs
  (`rbac.yaml` Role/RoleBinding).
- Pod: non-root (10001), no privilege escalation, read-only rootfs,
  drop ALL capabilities, RuntimeDefault seccomp, resource limits,
  default-deny NetworkPolicy (DNS egress only).
- Hardware/module-load tests never run here; they require an
  isolated test host (`SECURITY.md` §6).
