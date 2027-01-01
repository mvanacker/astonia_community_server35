# Astonia 3.5 Community Server - Multi-target Dockerfile
#
# Build from the repository root (the build context must be the root):
#   docker build -f docker/Dockerfile -t astonia:latest .
#   docker build -f docker/Dockerfile -t astonia:base --target runtime-base .
#   docker build -f docker/Dockerfile -t astonia:builder --target builder .
#
# Available targets:
#   builder            - Build environment for code customization
#   runtime-base       - Server without zones (for custom zones)
#   runtime-with-zones - Server with default zones (default)

# ============================================================================
# Stage 1: Builder - Build environment with all dependencies
# ============================================================================
FROM ubuntu:22.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN dpkg --add-architecture i386 && \
    apt-get update && \
    apt-get install -y \
        gcc-multilib \
        make \
        lib32z-dev \
        libargon2-dev:i386 \
        libmysqlclient-dev:i386 \
        git \
        vim \
        less \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /build

COPY Makefile ./
COPY src/ src/
COPY zones/ zones/
COPY install/create_tables.sql install/merc.sql install/

# SANITIZE=1 builds with AddressSanitizer + UBSan (see Makefile)
ARG SANITIZE=0
RUN mkdir -p .obj .dllobj && \
    make -j$(nproc) SANITIZE=$SANITIZE && \
    make chatserver SANITIZE=$SANITIZE

ENTRYPOINT []
CMD ["/bin/bash"]

# ============================================================================
# Stage 2: Runtime Base - Server without zones (for custom zone development)
# ============================================================================
FROM ubuntu:22.04 AS runtime-base

ENV DEBIAN_FRONTEND=noninteractive
ARG SANITIZE=0

RUN dpkg --add-architecture i386 && \
    apt-get update && \
    apt-get install -y \
        libc6:i386 \
        libz1:i386 \
        libargon2-1:i386 \
        libmysqlclient21:i386 \
        libstdc++6:i386 \
        libgcc-s1:i386 \
        mysql-client \
        procps \
    && if [ "$SANITIZE" = "1" ]; then apt-get install -y lib32asan6 lib32ubsan1; fi \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /server

COPY --from=builder /build/server35 /build/chatserver /build/create_account /build/create_character ./
COPY --from=builder /build/runtime/ runtime/

# Empty zones structure (mount your own), plus the generated item files
RUN mkdir -p zones/generic zones/presets && \
    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 22 23 24 25 26 27 28 29 30 33 36 37; do \
        mkdir -p zones/$i; \
    done
COPY --from=builder /build/zones/generic/weapons.itm /build/zones/generic/armor.itm zones/generic/

COPY --from=builder /build/install/create_tables.sql /build/install/merc.sql ./

COPY docker/docker-entrypoint.sh /entrypoint.sh
RUN chmod +x /entrypoint.sh

RUN echo "Welcome to Astonia Community Server" > motd.txt

EXPOSE 5554
EXPOSE 27584-27777

ENTRYPOINT ["/entrypoint.sh"]
CMD ["start"]

# ============================================================================
# Stage 3: Runtime with Zones - Ready to play (default)
# ============================================================================
FROM runtime-base AS runtime-with-zones

COPY --from=builder /build/zones/ zones/
