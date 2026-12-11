# Build-only image for the Kubernetes build Job (deploy/k8s/).
# Pin the base image by digest before use; the supplied placeholder is
# rejected by tools.supply_chain.validate_image_ref until replaced:
#   FROM docker.io/library/debian:bookworm-YYYYMMDD-slim@sha256:<real-digest>
FROM docker.io/library/debian:bookworm-slim@sha256:0000000000000000000000000000000000000000000000000000000000000000

# Versions recorded in dependencies.lock; exact installed versions are
# captured into sbom.cdx.json at build time (build-ci.sh --installed).
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential dkms git kmod python3 rsync \
    && rm -rf /var/lib/apt/lists/*

RUN groupadd --gid 10001 builder \
    && useradd --uid 10001 --gid 10001 --home-dir /src builder

WORKDIR /src
COPY --chown=10001:10001 . /src

USER 10001:10001
ENTRYPOINT ["./build-ci.sh"]
