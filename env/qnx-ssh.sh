#!/bin/bash
# Run a command on the QNX target:  env/qnx-ssh.sh 'uname -a'
# Copy files to the target's /tmp:  env/qnx-ssh.sh --put file...
set -euo pipefail
KEY="$(cd "$(dirname "$0")" && pwd)/out/qnxvm_key"
OPTS=(-i "$KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10)
if [ "${1:-}" = "--put" ]; then shift; scp "${OPTS[@]}" -P 2222 "$@" root@127.0.0.1:/tmp/
else ssh "${OPTS[@]}" -p 2222 root@127.0.0.1 "$@"; fi
