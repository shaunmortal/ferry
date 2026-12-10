#!/bin/bash
# Build Ferry's QNX programs and copy them to the QNX VM at /tmp/ferry. The old programs are
# removed first and the new ones stream straight into place: the target's disk has no room for a
# second copy, and frees what rm frees only at the next sync. Stop Ferry's programs first.
set -euo pipefail
cd "$(dirname "$0")/.."
env/run.sh ferry/qnx/build.sh
env/run.sh ferry/shim/build.sh
env/run.sh ferry/strip.sh
COPYFILE_DISABLE=1 tar --no-xattrs --format ustar -cf - -C ferry/build-target . | env/qnx-ssh.sh \
    'mkdir -p /tmp/ferry && cd /tmp/ferry && rm -f ferry-* i2c-ferry slm slmctl lib*.so* && sync && tar xf -'
echo "deployed to /tmp/ferry"
