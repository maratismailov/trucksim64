FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive
ENV PATH="/opt/crashsdk/bin:${PATH}"
ENV ROOT="/etc/n64"

RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    curl \
    gnupg \
    python3 \
    build-essential \
    git \
    && rm -rf /var/lib/apt/lists/*

# Add CrashOveride95's Modern N64 SDK (libultra + F3DEX2 + MIPS GCC) APT repository
RUN echo "deb [trusted=yes] https://crashoveride95.github.io/apt/ ./" \
    > /etc/apt/sources.list.d/n64sdk.list

RUN apt-get update && apt-get install -y --no-install-recommends \
    binutils-mips-n64 \
    gcc-mips-n64 \
    newlib-mips-n64 \
    n64sdk \
    makemask \
    libnusys \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
