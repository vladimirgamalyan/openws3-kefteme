# Build environment for the firmware: SDCC (pinned) + make + gcc (host tests) + python3 (bundle, font).
# Used by build.ps1 / build.sh; nothing is installed on the host.
#   docker build -t whoopstor-fw-build:sdcc-4.6.0 - < Dockerfile
FROM debian:bookworm-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends make gcc libc6-dev python3 git curl ca-certificates bzip2 \
 && rm -rf /var/lib/apt/lists/*

# SDCC 4.6.0, the official Linux binary from SourceForge, checked against its SHA-256 (md5 as published: 7c6aa04add287d50d2f0c452a41ad93e)
ARG SDCC_VERSION=4.6.0
ARG SDCC_SHA256=f6b929c62ed3082a26087885e0f1f9bf41878602ef1f57e40b11b4a01bf4f366
RUN curl -fsSL -o /tmp/sdcc.tar.bz2 \
      "https://sourceforge.net/projects/sdcc/files/sdcc-linux-amd64/${SDCC_VERSION}/sdcc-${SDCC_VERSION}-amd64-unknown-linux2.5.tar.bz2/download" \
 && echo "${SDCC_SHA256}  /tmp/sdcc.tar.bz2" | sha256sum -c - \
 && tar -xjf /tmp/sdcc.tar.bz2 -C /tmp \
 && cp -r /tmp/sdcc-${SDCC_VERSION}/* /usr/local/ \
 && rm -rf /tmp/sdcc.tar.bz2 /tmp/sdcc-${SDCC_VERSION} \
 && sdcc --version

# the source tree is mounted from the host (another owner): let git read it for the build id
RUN git config --system --add safe.directory '*'

WORKDIR /src
