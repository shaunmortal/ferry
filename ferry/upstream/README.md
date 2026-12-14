# Fixes for Linux, sent 11 Dec 2026

Sent by Ayush Kumar with `git am --signoff` and `git send-email`, as described below. The threads:
[tmp006 and tmp007](https://lore.kernel.org/all/20261211202328.70660-1-ayushkumar2.0ds@gmail.com/), [ads1100](https://lore.kernel.org/all/20261211202724.72070-1-ayushkumar2.0ds@gmail.com/), [tsl2583](https://lore.kernel.org/all/20261211202731.72090-1-ayushkumar2.0ds@gmail.com/),
[hmc5843](https://lore.kernel.org/all/20261211202737.72111-1-ayushkumar2.0ds@gmail.com/), [adxl313](https://lore.kernel.org/all/20261211202743.72134-1-ayushkumar2.0ds@gmail.com/), [adm1029](https://lore.kernel.org/all/20261211202751.72157-1-ayushkumar2.0ds@gmail.com/),
[lm93](https://lore.kernel.org/all/20261211202757.72180-1-ayushkumar2.0ds@gmail.com/).
On 12 Dec 2026 Guenter Roeck, the hwmon maintainer, applied the adm1029 and lm93 fixes
([adm1029](https://lore.kernel.org/all/a2025198-e253-4c19-a218-ba0bafe28b9a@roeck-us.net/), [lm93](https://lore.kernel.org/all/f25e1fe1-4d99-4788-86c3-90c8e49a1578@roeck-us.net/)).

One series and six single patches:

| Series | Patches | To | Cc |
|---|---|---|---|
| iio | `0001-iio-temperature-tmp006-…`, `0002-iio-temperature-tmp007-…` | Jonathan Cameron <jic23@kernel.org> | David Lechner <dlechner@baylibre.com>, Nuno Sá <nuno.sa@analog.com>, Andy Shevchenko <andy@kernel.org>, linux-iio@vger.kernel.org, linux-kernel@vger.kernel.org |
| ads1100 | `0003-iio-adc-ti-ads1100-…` | Jonathan Cameron <jic23@kernel.org> | David Lechner <dlechner@baylibre.com>, Nuno Sá <nuno.sa@analog.com>, Andy Shevchenko <andy@kernel.org>, linux-iio@vger.kernel.org, linux-kernel@vger.kernel.org |
| tsl2583 | `0004-iio-light-tsl2583-…` | Jonathan Cameron <jic23@kernel.org> | David Lechner <dlechner@baylibre.com>, Nuno Sá <nuno.sa@analog.com>, Andy Shevchenko <andy@kernel.org>, linux-iio@vger.kernel.org, linux-kernel@vger.kernel.org |
| hwmon | `0001-hwmon-adm1029-…` | Guenter Roeck <linux@roeck-us.net> | Corentin Labbe <clabbe.montjoie@gmail.com>, linux-hwmon@vger.kernel.org, linux-kernel@vger.kernel.org |
| lm93 | `0005-hwmon-lm93-…` | Guenter Roeck <linux@roeck-us.net> | linux-hwmon@vger.kernel.org, linux-kernel@vger.kernel.org |
| hmc5843 | `0006-iio-magnetometer-hmc5843-…` | Jonathan Cameron <jic23@kernel.org> | David Lechner <dlechner@baylibre.com>, Nuno Sá <nuno.sa@analog.com>, Andy Shevchenko <andy@kernel.org>, linux-iio@vger.kernel.org, linux-kernel@vger.kernel.org |
| adxl313 | `0007-iio-accel-adxl313-…` | Lucas Stankus <lucas.p.stankus@gmail.com>, Jonathan Cameron <jic23@kernel.org> | David Lechner <dlechner@baylibre.com>, Nuno Sá <nuno.sa@analog.com>, Andy Shevchenko <andy@kernel.org>, linux-iio@vger.kernel.org, linux-kernel@vger.kernel.org |

The lists come from torvalds/master's `MAINTAINERS` (`get_maintainer.pl`, 11 Dec 2026). The patches were written with an AI coding assistant,
and each says so. The kernel's rules for that (`Documentation/process/coding-assistants.rst`,
`generated-content.rst`): only a person signs off, and the person who does must understand the
patch and answer review for it. So the files here carry no `Signed-off-by:`; it is added by `git am --signoff`. How they were
sent:

1. Read each patch until you can explain the bug and the fix in your own words.
2. In a clone of torvalds/master (or the subsystem's tree: iio.git `togreg`, hwmon-staging
   `hwmon-next`), with `git config user.name`/`user.email` set to the `From:` name and address:
   `git am --signoff ferry/upstream/<patch>` (this checks that it applies and adds your
   `Signed-off-by:`), then `git format-patch -1 -o out` for each.
3. Run `scripts/get_maintainer.pl out/<patch>` in that tree, since the lists above may have changed.
4. Send with `git send-email --to=… --cc=… out/<patch>`. Send each row as its own mail thread.

All eight are regular bugs, not vulnerabilities, under `Documentation/process/threat-model.rst`:
they need a chip that reports register values the driver's tables do not cover, which the threat
model counts as a non-conforming device, or (adm1029) leak a few bytes that happen to lie past the
driver's data, a random information leak.

Both runtime PM fixes were checked on Linux (Ubuntu's 6.8 kernel, the driver built from v6.8 with
and without the fix, on Ferry's simulated bus): without the ads1100 fix, unbinding after autosuspend
prints "unbalanced disables for regulator-dummy" and a WARNING, and with it nothing; without the
tsl2583 fix the first power-on writes ATIME 0xff, and with it 0xdb (100 ms).

The lm93 fix was checked the same way, with the PROCHOT interval register at 0xfb: without it
`prochot1_interval` and `prochot2_interval` read 1685091679 and 7105653 and UBSAN reports index 11
out of range for `int [10]`, and with it both read 37200 and UBSAN is silent.

The tmp006, tmp007 and adm1029 fixes were checked the same way, each with the chip state on which
the judge first saw the bug (`tools/judge.py`, seed 1): without the fix UBSAN reports the index out
of range in each, and tmp006's `sampling_frequency` reads -1460450344.020621, bytes from past the
table; with it `sampling_frequency` fails with -EINVAL, adm1029's `fan1_min` and `fan2_min` read
1002 and 12533, and UBSAN is silent. The adm1029 patch does not apply to v6.8 as it is, so the same
change was made by hand there. The hmc5843 and adxl313 fixes were checked the same way, on the judge's first five states
(the fixed core module swapped in for the judge's, then put back): without the hmc5843
fix `sampling_frequency` read values such as -1461469528.020621 wherever bits 7:5 of CONFIG_REG_A
were set, which UBSAN cannot see (the table is reached through a pointer), and with it 10.000000,
the rate probe set; without the adxl313 fix it read 1768697701.796423534 and UBSAN reported index
out of range, and with it the file fails with -EINVAL for rate codes below 6 and UBSAN is silent.
None of the eight was tested on hardware.

## v2

Sent on 12 Dec 2026, 22:01 IST: tmp006 and tmp007
([cover letter](https://lore.kernel.org/all/20261212163050.98529-1-ayushkumar2.0ds@gmail.com/)) and
[tsl2583](https://lore.kernel.org/all/20261212163144.98636-1-ayushkumar2.0ds@gmail.com/).
ads1100's v2 waited a day, so that Andy could answer the reply of 12 Dec first, and was sent on
13 Dec 2026, 09:06 IST ([v2](https://lore.kernel.org/all/20261213033613.14295-1-ayushkumar2.0ds@gmail.com/)).

On 13 Dec 2026 Jonathan Cameron, the IIO maintainer, applied v2 of tmp006, tmp007 and tsl2583 to
the fixes-togreg branch of iio.git, the tmp006 and tmp007 fixes marked for stable.

The review on 12 Dec:

- Andy Shevchenko and Jonathan Cameron: the notes on how each bug was found and tested, and the
  AI note, go below the `---` line, out of the commit messages.
- tmp006, tmp007, tsl2583: Jonathan found them correct, apart from the commit messages.
- adxl313: a duplicate. Jonathan has already applied a fix by Lee Jones; he asks for a lore
  search before posting. Dropped from v2.
- hmc5843: a duplicate. Another fix for the same bug was posted that week and Jonathan reviewed
  it. Dropped from v2.
- ads1100: Jonathan asked to keep track of vdd in the runtime PM callbacks and skip the disable
  at unbind when it is already off. Andy asked whether `pm_runtime_disable()` calls the
  callbacks. `v2/0006` follows Jonathan, tested below, and `v2/ads1100-reply.txt` answers Andy.
- `v2/replies-12dec.txt`: short replies for the adxl313 and hmc5843 threads.

`v2/` holds tmp006 and tmp007 as one series with `cover-letter.txt`, tsl2583 with
`tsl2583-notes.txt`, and ads1100 with `ads1100-notes.txt`. Send each as a new thread.

`v2/prepare-v2.sh` does the steps below on a new branch, `ferry-v2`, from `origin/master`, and prints
the `git send-email` commands; it sends nothing. Run it in the kernel clone: its `git am --signoff`
adds the sender's own `Signed-off-by:`. Tested in a throwaway clone on 12 Dec 2026: the four patches
apply to torvalds/master and checkpatch reports only the sign-off it was not given.

In the kernel clone, after `git am` (which drops anything below `---`):

    git am --signoff ferry/upstream/v2/000[12]-*.patch
    git format-patch -v2 --cover-letter -2 -o out/tmp
    # cover-letter.txt: its first line replaces *** SUBJECT HERE ***, the rest *** BLURB HERE ***
    git am --signoff ferry/upstream/v2/0005-*.patch
    git notes add -F ferry/upstream/v2/tsl2583-notes.txt
    git format-patch -v2 --notes -1 -o out/tsl2583
    git am --signoff ferry/upstream/v2/0006-*.patch
    git notes add -F ferry/upstream/v2/ads1100-notes.txt
    git format-patch -v2 --notes -1 -o out/ads1100
    scripts/checkpatch.pl out/*/*.patch && scripts/get_maintainer.pl out/*/*.patch

### ads1100: the reviewers' alternatives, tested (12 Dec 2026)

Each variant was built from v6.8's `ti-ads1100.c` and bound to Ferry's simulated bus on Linux 6.8
(Colima VM): unbound after autosuspend, unbound right after a read (`runtime_status` active), and
bound where no chip answers (probe fails in `ads1100_setup()`). The script is
`ferry/linux/build/ads1100-var/run.sh` (not in git; the variants are listed below).

| Variant | Unbind after autosuspend | Unbind while active | Probe fails |
|---|---|---|---|
| v6.8 as is | unbalanced disables | unbalanced disables | clean |
| v1: resume the device before runtime PM is disabled | clean | clean | clean |
| `reg_disable` skips if `pm_runtime_status_suspended()` | clean | clean | vdd left enabled (user count +1, a WARNING) |
| `reg_disable` skips if `pm_runtime_suspended()` | unbalanced disables | unbalanced disables | clean |
| runtime PM before setup, get/put around it | unbalanced disables | unbalanced disables | unbalanced disables |
| that, plus the `pm_runtime_status_suspended()` check (Andy) | clean | clean | clean |
| v2: a flag kept by the runtime PM callbacks (Jonathan) | clean | clean | clean |

The "while active" column was first run 0.3 s after binding, with no read; the device had already
suspended by then, so that run did not test the active case. It was run again on 12 Dec evening
with a read just before the unbind (`runtime_status` read back as active), with the results above.

A `dump_stack()` in `ads1100_runtime_suspend()`, unbinding right after a read, shows why the active
case fails too: `pm_runtime_disable_action()` → `update_autosuspend()` → `rpm_idle()` →
`rpm_suspend()`. Turning autosuspend off suspends the device before runtime PM is disabled, so vdd is
off before `ads1100_reg_disable()` runs on every unbind. `v2/0006-…` applies the last variant to
torvalds/master's `ti-ads1100.c` (blob 9957c4d), the same lines as the tested change.

## Applied, and how to check it

Five of the fixes are commits in the maintainers' trees (checked 14 Dec 2026). Each is the patch
here as it was sent, diff unchanged: `git patch-id --stable` gives the commit and the file the same id.

| Fix | Tree, branch | Commit | Committed by | patch-id | The file here |
|---|---|---|---|---|---|
| adm1029 | groeck/linux-staging.git, `hwmon` | `da769950efffad05ea688190a8c9ac920067bb53` | Guenter Roeck, 14 Dec 2026, 03:23 UTC | `7db606d7483d` | `0001-hwmon-adm1029-…` |
| lm93 | groeck/linux-staging.git, `hwmon` | `06a514a3a8002195be545e99c5b9e9208a955e3e` | Guenter Roeck, 14 Dec 2026, 03:23 UTC | `5898ad02b79a` | `0005-hwmon-lm93-…` |
| tmp006 | jic23/iio.git, `fixes-togreg` | `3f935fb14a2b970076cb918d840d1f016f73771f` | Jonathan Cameron, 12 Dec 2026, 22:36 UTC | `173881184bb6` | `v2/0001-iio-temperature-tmp006-…` |
| tmp007 | jic23/iio.git, `fixes-togreg` | `9bf459015f67f9b459538ed43d497e572d232c65` | Jonathan Cameron, 12 Dec 2026, 22:36 UTC | `9031f0cc6170` | `v2/0002-iio-temperature-tmp007-…` |
| tsl2583 | jic23/iio.git, `fixes-togreg` | `f00cabd35f895687f355682e3e7b7328b996adde` | Jonathan Cameron, 12 Dec 2026, 22:33 UTC | `8cef7ad6c455` | `v2/0005-iio-light-tsl2583-…` |

Guenter Roeck first applied adm1029 and lm93 on 12 Dec 2026, 17:20 UTC, as `afdf8d6d8ff1` and
`92d6a6017390`. He has since rebased the `hwmon` branch twice: on 13 Dec, 18:26 UTC (`2102d544dcd9`
and `7d42b7c29216`), and on 14 Dec, 03:23 UTC, which gave the ids above. Each rebase gives the same
two patches new commit ids and the same patch-ids, so the check below finds them by subject. (Times in UTC; the dates elsewhere in this repository are in IST, UTC+5:30.)

kernel.org's web pages ask a browser to pass a bot check first; git does not. To check with git
alone (a shallow fetch, about 1 GB for both trees):

```sh
git patch-id --stable < ferry/upstream/0001-hwmon-adm1029-fix-out-of-bounds-read-of-fan_div-in-f.patch   # 7db606d7483d…
git init -q /tmp/kcheck && cd /tmp/kcheck
git fetch -q --depth=60 https://git.kernel.org/pub/scm/linux/kernel/git/groeck/linux-staging.git hwmon
git log --format='%h %cn %ci %s' FETCH_HEAD | grep -E 'adm1029|lm93'   # by subject: a rebase changes the ids
git show da769950efff | git patch-id --stable         # the same id as the file's
git fetch -q --depth=60 https://git.kernel.org/pub/scm/linux/kernel/git/jic23/iio.git fixes-togreg
git log -1 --format='%H %cn %ci %s' 3f935fb14a2b     # and the other two ids
```
