# Build environment for pmbootstrap (it does not run on macOS)
FROM alpine:3.22
RUN apk add --no-cache python3 git openssl sudo bash coreutils procps util-linux kmod e2fsprogs tar xz file multipath-tools
RUN adduser -D -s /bin/bash pmos && echo "pmos ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/pmos
USER pmos
WORKDIR /home/pmos
RUN git clone --depth 1 https://gitlab.nura.eco/nura/pmbootstrap.git \
 && mkdir -p .local/bin .local/var/pmbootstrap \
 && ln -s /home/pmos/pmbootstrap/pmbootstrap.py .local/bin/pmbootstrap
ENV PATH=/home/pmos/.local/bin:$PATH
CMD ["sleep", "infinity"]
