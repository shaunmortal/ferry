/*
 * Runtime PM with the rules of Linux v6.8 drivers/base/power/runtime.c: the usage count, the disable
 * depth, idle -> (auto)suspend, the pm_wq request and the autosuspend timer. Left out, because a ferry
 * driver process has none of them: parents and device links, irq_safe, PM QoS, wake IRQs, accounting.
 */
#include <ferry/kernel.h>

enum rpm_request { RPM_REQ_NONE = 0, RPM_REQ_IDLE, RPM_REQ_SUSPEND, RPM_REQ_AUTOSUSPEND, RPM_REQ_RESUME };

/* ponytail: one lock for every device's PM state; per-device locks if a process ever serves many */
static pthread_mutex_t pm_lock = PTHREAD_MUTEX_INITIALIZER;

static int rpm_idle(struct device *dev, int rpmflags);
static int rpm_suspend(struct device *dev, int rpmflags);
static int rpm_resume(struct device *dev, int rpmflags);
static void pm_runtime_work(struct work_struct *work);
static void pm_suspend_timer_fn(struct work_struct *work);

/* pm_runtime_init(), done on first use because struct device has no device_initialize() here */
static void pm_init(struct device *dev)
{
    if (dev->power.initialized)
        return;
    dev->power.initialized = true;
    dev->power.runtime_status = RPM_SUSPENDED;
    dev->power.last_status = RPM_INVALID;
    dev->power.disable_depth = 1;
    INIT_WORK(&dev->power.work, pm_runtime_work);
    INIT_DELAYED_WORK(&dev->power.timer, pm_suspend_timer_fn);
}

static void pm_enter(struct device *dev)
{
    pthread_mutex_lock(&pm_lock);
    pm_init(dev);
}

static void pm_leave(void)
{
    pthread_mutex_unlock(&pm_lock);
}

/* ponytail: the waits on power.wait_queue poll every 100 us; a condvar if that ever shows */
static void rpm_wait(void)
{
    pthread_mutex_unlock(&pm_lock);
    usleep(100);
    pthread_mutex_lock(&pm_lock);
}

static int (*rpm_get_callback(struct device *dev, size_t offset))(struct device *)
{
    const struct dev_pm_ops *ops = dev->driver ? dev->driver->pm : NULL;

    return ops ? *(int (**)(struct device *))((const char *)ops + offset) : NULL;
}

/* rpm_callback(): the callback runs without the lock, its result sticks in runtime_error */
static int rpm_callback(struct device *dev, size_t offset)
{
    int (*cb)(struct device *) = rpm_get_callback(dev, offset);
    int retval = 0;

    if (cb) {
        pthread_mutex_unlock(&pm_lock);
        retval = cb(dev);
        pthread_mutex_lock(&pm_lock);
    }
    dev->power.runtime_error = retval;
    return retval != -EACCES ? retval : -EIO;
}

static void rpm_queue(struct device *dev, int request)
{
    dev->power.request = request;
    if (!dev->power.request_pending) {
        dev->power.request_pending = true;
        schedule_work(&dev->power.work);
    }
}

static void pm_runtime_deactivate_timer(struct device *dev)
{
    if (dev->power.timer_expires > 0) {
        cancel_delayed_work(&dev->power.timer);
        dev->power.timer_expires = 0;
    }
}

static void pm_runtime_cancel_pending(struct device *dev)
{
    pm_runtime_deactivate_timer(dev);
    dev->power.request = RPM_REQ_NONE;
}

static u64 pm_runtime_autosuspend_expiration(struct device *dev)
{
    u64 expires;

    if (!dev->power.use_autosuspend || dev->power.autosuspend_delay < 0)
        return 0;
    expires = dev->power.last_busy + (u64)dev->power.autosuspend_delay * NSEC_PER_MSEC;
    return expires > ktime_get_ns() ? expires : 0;
}

static int rpm_check_suspend_allowed(struct device *dev)
{
    if (dev->power.runtime_error)
        return -EINVAL;
    if (dev->power.disable_depth > 0)
        return -EACCES;
    if (dev->power.usage_count)
        return -EAGAIN;
    if ((dev->power.deferred_resume && dev->power.runtime_status == RPM_SUSPENDING) ||
        (dev->power.request_pending && dev->power.request == RPM_REQ_RESUME))
        return -EAGAIN;
    return dev->power.runtime_status == RPM_SUSPENDED;
}

static int rpm_idle(struct device *dev, int rpmflags)
{
    int (*callback)(struct device *);
    int retval = rpm_check_suspend_allowed(dev);

    if (retval < 0)
        ;
    else if (dev->power.runtime_status != RPM_ACTIVE)
        retval = -EAGAIN;
    else if (dev->power.request_pending && dev->power.request > RPM_REQ_IDLE)
        retval = -EAGAIN;
    else if (dev->power.idle_notification)
        retval = -EINPROGRESS;
    if (retval)
        return retval;

    dev->power.request = RPM_REQ_NONE;
    callback = rpm_get_callback(dev, offsetof(struct dev_pm_ops, runtime_idle));
    if (!callback)
        return rpm_suspend(dev, rpmflags | RPM_AUTO);
    if (rpmflags & RPM_ASYNC) {
        rpm_queue(dev, RPM_REQ_IDLE);
        return 0;
    }
    dev->power.idle_notification = true;
    pthread_mutex_unlock(&pm_lock);
    retval = callback(dev);
    pthread_mutex_lock(&pm_lock);
    dev->power.idle_notification = false;
    return retval ? retval : rpm_suspend(dev, rpmflags | RPM_AUTO);
}

/* hrtimer_start_range_ns() for the autosuspend timer: a delayed work a jiffy past the expiry */
static void rpm_start_timer(struct device *dev, u64 expires)
{
    u64 now = ktime_get_ns();

    dev->power.timer_expires = expires;
    mod_delayed_work(NULL, &dev->power.timer,
                     expires > now ? msecs_to_jiffies(DIV_ROUND_UP(expires - now, NSEC_PER_MSEC)) + 1 : 0);
}

static int rpm_suspend(struct device *dev, int rpmflags)
{
    int retval;

repeat:
    retval = rpm_check_suspend_allowed(dev);
    if (retval < 0)
        return retval;
    if (dev->power.runtime_status == RPM_RESUMING && !(rpmflags & RPM_ASYNC))
        retval = -EAGAIN;
    if (retval)
        return retval;

    if ((rpmflags & RPM_AUTO) && dev->power.runtime_status != RPM_SUSPENDING) {
        u64 expires = pm_runtime_autosuspend_expiration(dev);

        if (expires != 0) {
            dev->power.request = RPM_REQ_NONE;
            if (!(dev->power.timer_expires && dev->power.timer_expires <= expires))
                rpm_start_timer(dev, expires);
            dev->power.timer_autosuspends = 1;
            return 0;
        }
    }
    pm_runtime_cancel_pending(dev);

    if (dev->power.runtime_status == RPM_SUSPENDING) {
        if (rpmflags & (RPM_ASYNC | RPM_NOWAIT))
            return -EINPROGRESS;
        rpm_wait();
        goto repeat;
    }
    if (rpmflags & RPM_ASYNC) {
        rpm_queue(dev, (rpmflags & RPM_AUTO) ? RPM_REQ_AUTOSUSPEND : RPM_REQ_SUSPEND);
        return 0;
    }

    dev->power.runtime_status = RPM_SUSPENDING;
    retval = rpm_callback(dev, offsetof(struct dev_pm_ops, runtime_suspend));
    if (retval) {
        dev->power.runtime_status = RPM_ACTIVE;
        dev->power.deferred_resume = false;
        if (retval == -EAGAIN || retval == -EBUSY) {
            dev->power.runtime_error = 0;
            if ((rpmflags & RPM_AUTO) && pm_runtime_autosuspend_expiration(dev) != 0)
                goto repeat;
        } else {
            pm_runtime_cancel_pending(dev);
        }
        return retval;
    }
    dev->power.runtime_status = RPM_SUSPENDED;
    pm_runtime_deactivate_timer(dev);
    if (dev->power.deferred_resume) {
        dev->power.deferred_resume = false;
        rpm_resume(dev, 0);
        return -EAGAIN;
    }
    return 0;
}

static int rpm_resume(struct device *dev, int rpmflags)
{
    int retval = 0;

repeat:
    if (dev->power.runtime_error)
        retval = -EINVAL;
    else if (dev->power.disable_depth > 0)
        retval = dev->power.runtime_status == RPM_ACTIVE && dev->power.last_status == RPM_ACTIVE ? 1 : -EACCES;
    if (retval)
        return retval;

    dev->power.request = RPM_REQ_NONE;
    if (!dev->power.timer_autosuspends)
        pm_runtime_deactivate_timer(dev);
    if (dev->power.runtime_status == RPM_ACTIVE)
        return 1;

    if (dev->power.runtime_status == RPM_RESUMING || dev->power.runtime_status == RPM_SUSPENDING) {
        if (rpmflags & (RPM_ASYNC | RPM_NOWAIT)) {
            if (dev->power.runtime_status == RPM_SUSPENDING) {
                dev->power.deferred_resume = true;
                if (rpmflags & RPM_NOWAIT)
                    retval = -EINPROGRESS;
            } else {
                retval = -EINPROGRESS;
            }
            return retval;
        }
        rpm_wait();
        goto repeat;
    }
    if (rpmflags & RPM_ASYNC) {
        rpm_queue(dev, RPM_REQ_RESUME);
        return 0;
    }

    dev->power.runtime_status = RPM_RESUMING;
    retval = rpm_callback(dev, offsetof(struct dev_pm_ops, runtime_resume));
    if (retval) {
        dev->power.runtime_status = RPM_SUSPENDED;
        pm_runtime_cancel_pending(dev);
    } else {
        dev->power.runtime_status = RPM_ACTIVE;
        dev->power.last_busy = ktime_get_ns();
    }
    if (retval >= 0)
        rpm_idle(dev, RPM_ASYNC);
    return retval;
}

static void pm_runtime_work(struct work_struct *work)
{
    struct device *dev = container_of(work, struct device, power.work);
    int req;

    pthread_mutex_lock(&pm_lock);
    if (dev->power.request_pending) {
        req = dev->power.request;
        dev->power.request = RPM_REQ_NONE;
        dev->power.request_pending = false;
        switch (req) {
        case RPM_REQ_IDLE: rpm_idle(dev, RPM_NOWAIT); break;
        case RPM_REQ_SUSPEND: rpm_suspend(dev, RPM_NOWAIT); break;
        case RPM_REQ_AUTOSUSPEND: rpm_suspend(dev, RPM_NOWAIT | RPM_AUTO); break;
        case RPM_REQ_RESUME: rpm_resume(dev, RPM_NOWAIT); break;
        }
    }
    pthread_mutex_unlock(&pm_lock);
}

static void pm_suspend_timer_fn(struct work_struct *work)
{
    struct device *dev = container_of(to_delayed_work(work), struct device, power.timer);
    u64 expires;

    pthread_mutex_lock(&pm_lock);
    expires = dev->power.timer_expires;
    if (expires > 0 && expires < ktime_get_ns()) {
        dev->power.timer_expires = 0;
        rpm_suspend(dev, dev->power.timer_autosuspends ? (RPM_ASYNC | RPM_AUTO) : RPM_ASYNC);
    }
    pthread_mutex_unlock(&pm_lock);
}

/* rpm_drop_usage_count() */
static int rpm_drop_usage_count(struct device *dev)
{
    if (dev->power.usage_count > 0)
        return --dev->power.usage_count;
    dev_warn(dev, "Runtime PM usage count underflow!\n");
    return -EINVAL;
}

int __pm_runtime_idle(struct device *dev, int rpmflags)
{
    int retval;

    pm_enter(dev);
    retval = (rpmflags & RPM_GET_PUT) ? rpm_drop_usage_count(dev) : 0;
    if (retval == 0)
        retval = rpm_idle(dev, rpmflags);
    else if (retval > 0)
        retval = 0;
    pm_leave();
    return retval;
}

int __pm_runtime_suspend(struct device *dev, int rpmflags)
{
    int retval;

    pm_enter(dev);
    retval = (rpmflags & RPM_GET_PUT) ? rpm_drop_usage_count(dev) : 0;
    if (retval == 0)
        retval = rpm_suspend(dev, rpmflags);
    else if (retval > 0)
        retval = 0;
    pm_leave();
    return retval;
}

int __pm_runtime_resume(struct device *dev, int rpmflags)
{
    int retval;

    pm_enter(dev);
    if (rpmflags & RPM_GET_PUT)
        dev->power.usage_count++;
    retval = rpm_resume(dev, rpmflags);
    pm_leave();
    return retval;
}

int __pm_runtime_set_status(struct device *dev, unsigned int status)
{
    if (status != RPM_ACTIVE && status != RPM_SUSPENDED)
        return -EINVAL;
    pm_enter(dev);
    if (!dev->power.runtime_error && !dev->power.disable_depth) {
        pm_leave();
        return -EAGAIN;
    }
    dev->power.disable_depth++;
    dev->power.runtime_status = status;
    dev->power.runtime_error = 0;
    pm_leave();
    pm_runtime_enable(dev);
    return 0;
}

void pm_runtime_enable(struct device *dev)
{
    pm_enter(dev);
    if (!dev->power.disable_depth)
        dev_warn(dev, "Unbalanced %s!\n", __func__);
    else if (--dev->power.disable_depth == 0)
        dev->power.last_status = RPM_INVALID;
    pm_leave();
}

int devm_pm_runtime_enable(struct device *dev)
{
    pm_runtime_enable(dev);
    return 0;
}

/* __pm_runtime_barrier(), called with the lock held */
static void pm_runtime_barrier_locked(struct device *dev)
{
    pm_runtime_deactivate_timer(dev);
    if (dev->power.request_pending) {
        dev->power.request = RPM_REQ_NONE;
        pthread_mutex_unlock(&pm_lock);
        cancel_work_sync(&dev->power.work);
        pthread_mutex_lock(&pm_lock);
        dev->power.request_pending = false;
    }
    while (dev->power.runtime_status == RPM_SUSPENDING || dev->power.runtime_status == RPM_RESUMING ||
           dev->power.idle_notification)
        rpm_wait();
}

void __pm_runtime_disable(struct device *dev, bool check_resume)
{
    pm_enter(dev);
    if (dev->power.disable_depth > 0) {
        dev->power.disable_depth++;
        pm_leave();
        return;
    }
    if (check_resume && dev->power.request_pending && dev->power.request == RPM_REQ_RESUME) {
        dev->power.usage_count++;
        rpm_resume(dev, 0);
        dev->power.usage_count--;
    }
    dev->power.disable_depth++;
    pm_runtime_barrier_locked(dev);
    dev->power.last_status = dev->power.runtime_status;
    pm_leave();
}

/* update_autosuspend(), called with the lock held */
static void update_autosuspend(struct device *dev, int old_delay, int old_use)
{
    int delay = dev->power.autosuspend_delay;

    if (dev->power.use_autosuspend && delay < 0) {
        if (!old_use || old_delay >= 0) {
            dev->power.usage_count++;
            rpm_resume(dev, 0);
        }
    } else {
        if (old_use && old_delay < 0)
            dev->power.usage_count--;
        rpm_idle(dev, RPM_AUTO);
    }
}

void pm_runtime_set_autosuspend_delay(struct device *dev, int delay)
{
    int old_delay, old_use;

    pm_enter(dev);
    old_delay = dev->power.autosuspend_delay;
    old_use = dev->power.use_autosuspend;
    dev->power.autosuspend_delay = delay;
    update_autosuspend(dev, old_delay, old_use);
    pm_leave();
}

void __pm_runtime_use_autosuspend(struct device *dev, bool use)
{
    int old_delay, old_use;

    pm_enter(dev);
    old_delay = dev->power.autosuspend_delay;
    old_use = dev->power.use_autosuspend;
    dev->power.use_autosuspend = use;
    update_autosuspend(dev, old_delay, old_use);
    pm_leave();
}

void pm_runtime_get_noresume(struct device *dev)
{
    pm_enter(dev);
    dev->power.usage_count++;
    pm_leave();
}

void pm_runtime_put_noidle(struct device *dev)
{
    pm_enter(dev);
    if (dev->power.usage_count > 0)
        dev->power.usage_count--;
    pm_leave();
}

void pm_runtime_mark_last_busy(struct device *dev)
{
    pm_enter(dev);
    dev->power.last_busy = ktime_get_ns();
    pm_leave();
}

bool pm_runtime_suspended(struct device *dev)
{
    bool ret;

    pm_enter(dev);
    ret = dev->power.runtime_status == RPM_SUSPENDED && !dev->power.disable_depth;
    pm_leave();
    return ret;
}

bool pm_runtime_active(struct device *dev)
{
    bool ret;

    pm_enter(dev);
    ret = dev->power.runtime_status == RPM_ACTIVE || dev->power.disable_depth;
    pm_leave();
    return ret;
}

bool pm_runtime_status_suspended(struct device *dev)
{
    bool ret;

    pm_enter(dev);
    ret = dev->power.runtime_status == RPM_SUSPENDED;
    pm_leave();
    return ret;
}

/* system sleep never happens to a ferry process; these only fill DEFINE_RUNTIME_DEV_PM_OPS() */
int pm_runtime_force_suspend(struct device *dev)
{
    (void)dev;
    return 0;
}

int pm_runtime_force_resume(struct device *dev)
{
    (void)dev;
    return 0;
}

/*
 * Run a request that probe left on pm_wq before the device is reported bound. On Linux the kernel
 * worker runs it long before a user process can open the new sysfs files; here a reader could win.
 */
void ferry_pm_settle(struct device *dev)
{
    if (dev->power.initialized)
        flush_work(&dev->power.work);
}
