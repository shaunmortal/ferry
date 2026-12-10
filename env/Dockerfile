# QNX SDP 8.0 build container for Apple Silicon Macs (C only).
# The SDP's Linux x86_64 host tools run in a linux/amd64 container under Rosetta;
# the SDP itself lives on the Mac (~/qnx800) and is bind-mounted in.
# Approach adapted from theoxfaber/qnx-bulkhead (MIT) and QNX's docker-mac.
FROM ubuntu:24.04
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential ca-certificates curl file git python3 xz-utils bc rsync \
        openssh-client sudo less \
    && rm -rf /var/lib/apt/lists/*
ARG USER_NAME
ARG USER_ID
ARG GROUP_ID
RUN userdel -r ubuntu 2>/dev/null || true; \
    getent group ${GROUP_ID} || groupadd --gid ${GROUP_ID} ${USER_NAME}; \
    useradd --uid ${USER_ID} --gid ${GROUP_ID} --create-home --shell /bin/bash ${USER_NAME}; \
    echo "${USER_NAME} ALL=(ALL) NOPASSWD:ALL" > /etc/sudoers.d/${USER_NAME}
USER ${USER_NAME}
WORKDIR /home/${USER_NAME}
RUN echo '[ -f "$HOME/qnx800/qnxsdp-env.sh" ] && source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null' >> ~/.bashrc
CMD ["/bin/bash"]
