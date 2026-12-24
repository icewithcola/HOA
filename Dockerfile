FROM ubuntu:22.04

# Linux x86_64 builder. The Android SDK and build caches are mounted at runtime.
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        bash ca-certificates curl file git git-lfs gnupg patch rsync wget xz-utils zip unzip \
        openjdk-17-jdk-headless python3 python3-pip python3-venv ruby \
        bison build-essential ccache cmake flex g++-multilib gcc-multilib gperf m4 ninja-build \
        lib32ncurses-dev lib32z1-dev libc6-dev-i386 libgl1-mesa-dev libx11-dev \
        libxml2-utils xsltproc zlib1g-dev \
    && rm -rf /var/lib/apt/lists/* \
    && ln -sf /bin/bash /bin/sh \
    && rsync --version

ENV JAVA_HOME=/usr/lib/jvm/java-17-openjdk-amd64
