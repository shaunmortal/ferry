# Fixes for Linux, sent 11 Dec 2026

Sent by Ayush Kumar with `git am --signoff` and `git send-email`, as described below. The threads:
[tmp006 and tmp007](https://lore.kernel.org/all/20261211202328.70660-1-ayushkumar2.0ds@gmail.com/), [ads1100](https://lore.kernel.org/all/20261211202724.72070-1-ayushkumar2.0ds@gmail.com/), [tsl2583](https://lore.kernel.org/all/20261211202731.72090-1-ayushkumar2.0ds@gmail.com/),
[hmc5843](https://lore.kernel.org/all/20261211202737.72111-1-ayushkumar2.0ds@gmail.com/), [adxl313](https://lore.kernel.org/all/20261211202743.72134-1-ayushkumar2.0ds@gmail.com/), [adm1029](https://lore.kernel.org/all/20261211202751.72157-1-ayushkumar2.0ds@gmail.com/),
[lm93](https://lore.kernel.org/all/20261211202757.72180-1-ayushkumar2.0ds@gmail.com/).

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
patch and answer review for it. So the patches carry no `Signed-off-by:`. Before sending:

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

## v2, drafted 12 Dec 2026, not sent yet

Andy Shevchenko asked for two changes. First, the paragraphs on how each bug was found and
tested, and the AI note, move out of the commit messages into the comment block. Second, the
patches that fix the same problem go out as one series. `v2/` holds tmp006, tmp007, hmc5843
and adxl313 as one series with `cover-letter.txt`, and tsl2583 alone with `tsl2583-notes.txt`.
The code is the same as v1. `0006` is ads1100 with a corrected commit message and the same code; it waits until the review settles how to fix it (tests below). Send v2 only
after Jonathan Cameron has had a few days to comment, as a new thread.

In the kernel clone, after `git am` (which drops anything below `---`):

    git am --signoff ferry/upstream/v2/000[1-4]-*.patch
    git format-patch -v2 --cover-letter -4 -o out/oob
    # cover-letter.txt: its first line replaces *** SUBJECT HERE ***, the rest *** BLURB HERE ***
    git am --signoff ferry/upstream/v2/0005-*.patch
    git notes add -F ferry/upstream/v2/tsl2583-notes.txt
    git format-patch -v2 --notes -1 -o out/tsl2583
    scripts/checkpatch.pl out/*/*.patch && scripts/get_maintainer.pl out/oob/*.patch

### ads1100: the reviewer's alternatives, tested (12 Dec 2026)

Each variant was built from v6.8's `ti-ads1100.c` and bound to Ferry's simulated bus on Linux 6.8
(Colima VM): unbound after autosuspend, unbound right after a read (device active), and bound where
no chip answers (probe fails in `ads1100_setup()`).

| Variant | Unbind after autosuspend | Unbind while active | Probe fails |
|---|---|---|---|
| v6.8 as is | unbalanced disables | unbalanced disables | clean |
| this fix | clean | clean | clean |
| `reg_disable` skips if `pm_runtime_status_suspended()` | clean | clean | vdd left enabled (user count +1, a WARNING) |
| `reg_disable` skips if `pm_runtime_suspended()` | unbalanced disables | unbalanced disables | clean |
| runtime PM before setup, get/put around it | unbalanced disables | unbalanced disables | unbalanced disables |

A `dump_stack()` in `ads1100_runtime_suspend()` shows why the active case fails too:
`pm_runtime_disable_action()` → `update_autosuspend()` → `rpm_idle()` → `rpm_suspend()`. Turning
autosuspend off suspends the device before runtime PM is disabled, on every unbind. v1's commit message
says "after it has autosuspended"; `v2/0006-…` says every unbind, with the same code.
`v2/ads1100-followup.txt` is a reply with these results, for when the review asks.
