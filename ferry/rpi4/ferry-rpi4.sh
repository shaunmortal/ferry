# Runs at boot in the RPi4 image: binds each Ferry driver to a chip model of QEMU's on /dev/i2c1,
# then prints every file the drivers serve. Lines start with "FERRY " so run.sh can pick them out.
start() {   # binary, i2c name, address
    /proc/boot/ferry-$1 -b /dev/i2c1 -a $3 -n $2 -B 1 -o /run/probe-$2 &
    waitfor /run/probe-$2 30 >/dev/null 2>&1
    echo "FERRY probe $2 $3 $(cat /run/probe-$2 2>/dev/null || echo timeout)"
}
start lm75 tmp105 0x48
start tmp421 tmp421 0x4c
start dps310 dps310 0x77
start isl68137 isl69260 0x60
start max34440 max34451 0x4e
start max31785 max31785 0x52
for f in /sys/class/hwmon/hwmon*/* /sys/bus/iio/devices/iio:device*/*; do
    [ -f "$f" ] && echo "FERRY $f=$(cat $f 2>&1)"
done
echo "FERRY done"
