# Build container for customizations.exe: Debian + the mingw-w64 cross toolchain,
# so the exe never depends on the host's toolchain.
FROM debian:bookworm-slim
RUN apt-get update \
    && apt-get install -y --no-install-recommends gcc-mingw-w64-x86-64 cmake make \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
