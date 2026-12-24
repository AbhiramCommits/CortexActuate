# Everything needed to build, test and emulate: see "How to run" in README.md.
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates clang-format cmake curl g++ git make python3 libicu74 \
        gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib
RUN mkdir /opt/renode \
    && case "$(uname -m)" in aarch64) p=linux-arm64-portable ;; *) p=linux-portable ;; esac \
    && curl -fsSL "https://github.com/renode/renode/releases/download/v1.17.1/renode-1.17.1.$p.tar.gz" \
        | tar xz -C /opt/renode --strip-components=1 \
    && ln -s /opt/renode/renode /usr/local/bin/renode
