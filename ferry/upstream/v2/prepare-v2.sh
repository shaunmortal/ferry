#!/bin/sh
# Prepare v2 of the tmp006+tmp007, tsl2583 and ads1100 fixes. Sends nothing.
# Run it yourself, inside your torvalds/linux clone:
#     cd ~/linux && sh /Users/Happy/qnx/ferry/upstream/v2/prepare-v2.sh
# `git am --signoff` adds YOUR Signed-off-by, so read each patch first: you
# certify it (Documentation/process/submitting-patches.rst, "Developer's
# Certificate of Origin"). The patches go on a new branch, ferry-v2, from
# origin/master; master is left as it is. Output: out/v2/{tmp,tsl2583,ads1100}.
set -eu
V=$(cd "$(dirname "$0")" && pwd)
[ -f MAINTAINERS ] || { echo "run this inside the kernel clone"; exit 1; }
git rev-parse -q --verify refs/heads/ferry-v2 >/dev/null && { echo "branch ferry-v2 exists; delete it or rename it first"; exit 1; }
[ -e out/v2 ] && { echo "out/v2 exists; move it away first"; exit 1; }
git switch -q -c ferry-v2 origin/master

git am -q --signoff "$V"/0001-*.patch "$V"/0002-*.patch
git format-patch -q -v2 --cover-letter -2 -o out/v2/tmp
python3 - "$V/cover-letter.txt" out/v2/tmp/v2-0000-cover-letter.patch <<'EOF'
import sys
src, dst = sys.argv[1], sys.argv[2]
subject, _, blurb = open(src).read().partition("\n")
t = open(dst).read()
assert "*** SUBJECT HERE ***" in t and "*** BLURB HERE ***" in t
t = t.replace("*** SUBJECT HERE ***", subject).replace("*** BLURB HERE ***", blurb.strip("\n"))
open(dst, "w").write(t)
EOF

git am -q --signoff "$V"/0005-*.patch
git notes add -F "$V/tsl2583-notes.txt"
git format-patch -q -v2 --notes -1 -o out/v2/tsl2583

git am -q --signoff "$V"/0006-*.patch
git notes add -F "$V/ads1100-notes.txt"
git format-patch -q -v2 --notes -1 -o out/v2/ads1100

for p in out/v2/*/v2-000[1-9]-*.patch; do scripts/checkpatch.pl --strict -q "$p" || true; done
ls out/v2/*/
cat <<'EOF'

Ready. Read out/v2/*/*.patch, then send each set as its own thread:

  for d in tmp tsl2583 ads1100; do
    git send-email --to="Jonathan Cameron <jic23@kernel.org>" \
      --cc="David Lechner <dlechner@baylibre.com>" --cc="Nuno Sá <nuno.sa@analog.com>" \
      --cc="Andy Shevchenko <andy@kernel.org>" \
      --cc=linux-iio@vger.kernel.org --cc=linux-kernel@vger.kernel.org out/v2/$d/*.patch
  done

To go back: git switch master && git branch -D ferry-v2 && rm -r out/v2
EOF
