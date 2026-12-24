FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
ENV N64_INST=/opt/libdragon
ENV PATH="/opt/libdragon/bin:${PATH}"

RUN apt-get update && apt-get install -y --no-install-recommends \
    curl \
    ca-certificates \
    git \
    python3 \
    build-essential \
    pkg-config \
    libpng-dev \
    zlib1g-dev \
    libmpfr6 \
    libmpc3 \
    libgmp10 \
    && rm -rf /var/lib/apt/lists/*

# Install prebuilt official libdragon MIPS64 GCC toolchain (.deb -> /opt/libdragon)
RUN curl -fSL "https://github.com/DragonMinded/libdragon/releases/download/toolchain-continuous-prerelease/gcc-toolchain-mips64-x86_64.deb" -o /tmp/toolchain.deb && \
    dpkg -i /tmp/toolchain.deb && \
    rm -f /tmp/toolchain.deb && \
    mips64-elf-gcc --version

# Build and install libdragon (preview branch, required by tiny3d)
RUN git clone --depth 1 --branch preview https://github.com/DragonMinded/libdragon.git /tmp/libdragon-src && \
    cd /tmp/libdragon-src && \
    make -j$(nproc) install-mk && \
    make -j$(nproc) && \
    make -j$(nproc) install && \
    make -j$(nproc) tools && \
    make -j$(nproc) tools-install && \
    rm -rf /tmp/libdragon-src

# Build and install tiny3d (library + gltf_to_t3d tool)
RUN git clone --depth 1 https://github.com/HailToDodongo/tiny3d.git /opt/tiny3d && \
    cd /opt/tiny3d && \
    make -j$(nproc) && \
    make install && \
    make -C tools/gltf_importer -j$(nproc) && \
    make -C tools/gltf_importer install

ENV T3D_INST=/opt/tiny3d
WORKDIR /workspace
