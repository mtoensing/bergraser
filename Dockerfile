FROM ubuntu:22.04
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential git ca-certificates python3 python3-pip python3-dev \
    pkg-config libsdl2-dev libgles-dev libegl-dev mame-tools p7zip-full \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /repo
