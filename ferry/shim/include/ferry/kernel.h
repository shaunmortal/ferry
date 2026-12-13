/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Ferry: the Linux kernel, as far as an I2C sensor driver can tell, on QNX 8.0.
 *
 * Every <linux/...> header a driver includes leads here (shim/include/linux/), so an
 * unmodified driver source from Linux v6.8 compiles with qcc. A driver runs as an ordinary
 * QNX process: probe() runs at start, and the files it would have had in sysfs are served
 * by a resource manager (shim/src/serve.c). Behaviour follows Linux v6.8, which is also the
 * judge: tools/diff.py runs each driver on both and compares every byte (third_party/linux/ref
 * holds the Linux sources this file follows).
 *
 * Process lifetime is the device lifetime: devm_* resources are never released, because the
 * device goes away only when the process does.
 */
#ifndef FERRY_KERNEL_H
#define FERRY_KERNEL_H

/* the C library's clock(): a name drivers use for their own (max6650's module parameter) */
#define clock ferry_libc_clock
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <sys/stat.h>
#include <strings.h>
#undef clock

/* the judge kernel's configuration (Ubuntu arm64), where a driver tests it */
#define CONFIG_OF 1
#define CONFIG_PM 1
/* include/linux/kconfig.h */
#define __ARG_PLACEHOLDER_1 0,
#define __take_second_arg(__ignored, val, ...) val
#define __is_defined(x) ___is_defined(x)
#define ___is_defined(val) ____is_defined(__ARG_PLACEHOLDER_##val)
#define ____is_defined(arg1_or_junk) __take_second_arg(arg1_or_junk 1, 0)
#define IS_ENABLED(option) __is_defined(option)
#define IS_BUILTIN(option) __is_defined(option)
#define IS_REACHABLE(option) __is_defined(option)
#define CONFIG_PM_SLEEP 1

/* ---- types ---------------------------------------------------------------------------- */
typedef uint8_t u8;   typedef int8_t s8;
typedef uint16_t u16; typedef int16_t s16;
typedef uint32_t u32; typedef int32_t s32;
typedef unsigned long long u64; typedef long long s64;   /* as on Linux, so %llu fits */
typedef u8 __u8; typedef u16 __u16; typedef u32 __u32; typedef u64 __u64;
typedef s8 __s8; typedef s16 __s16; typedef s32 __s32; typedef s64 __s64;
typedef u16 __le16; typedef u16 __be16; typedef u32 __le32; typedef u32 __be32;
typedef u64 __le64; typedef u64 __be64;
typedef unsigned short umode_t;
typedef unsigned long kernel_ulong_t;
typedef unsigned int gfp_t;
typedef s64 ktime_t;
typedef long long loff_kt;
struct list_head { struct list_head *next, *prev; };
#define INIT_LIST_HEAD(l) do { (l)->next = (l); (l)->prev = (l); } while (0)

/* ---- compiler and helpers ------------------------------------------------------------ */
#define __iomem
#define __user
#define __force
#define __bitwise
#define __init
#define __exit
#define __initdata
#define __initconst
#define __devinit
#define __read_mostly
#define __always_inline inline __attribute__((always_inline))
#define noinline __attribute__((noinline))
#define __maybe_unused __attribute__((unused))
#define __always_unused __attribute__((unused))
#define __used __attribute__((used))
#define __packed __attribute__((packed))
#define __aligned(x) __attribute__((aligned(x)))
#define __must_check __attribute__((warn_unused_result))
#define __printf(a, b) __attribute__((format(printf, a, b)))
#define __cold
#define __counted_by(x)
#define __cacheline_aligned __aligned(64)
#define ____cacheline_aligned __aligned(64)
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define fallthrough __attribute__((__fallthrough__))
#define ARCH_DMA_MINALIGN 64
#define READ_ONCE(x) (*(volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, v) (*(volatile __typeof__(x) *)&(x) = (v))
#define barrier() __asm__ __volatile__("" ::: "memory")

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BIT(n) (1UL << (n))
#define BIT_ULL(n) (1ULL << (n))
/* include/linux/bits.h and compiler.h of Linux v6.8: GENMASK(l, h) with constant l > h fails to build */
#define __is_constexpr(x) (sizeof(int) == sizeof(*(8 ? ((void *)((long)(x) * 0l)) : (int *)8)))
#define GENMASK_INPUT_CHECK(h, l) (BUILD_BUG_ON_ZERO(__builtin_choose_expr(__is_constexpr((l) > (h)), (l) > (h), 0)))
#define GENMASK(h, l) (GENMASK_INPUT_CHECK(h, l) + (((~0UL) - (1UL << (l)) + 1) & (~0UL >> (8 * sizeof(long) - 1 - (h)))))
#define GENMASK_ULL(h, l) (GENMASK_INPUT_CHECK(h, l) + (((~0ULL) - (1ULL << (l)) + 1) & (~0ULL >> (64 - 1 - (h)))))
#define BITS_PER_LONG 64
#define BITS_PER_BYTE 8
#define BITS_TO_LONGS(n) (((n) + BITS_PER_LONG - 1) / BITS_PER_LONG)
#define DECLARE_BITMAP(name, bits) unsigned long name[BITS_TO_LONGS(bits)]
#define container_of(ptr, type, member) ((type *)(void *)((char *)(ptr) - offsetof(type, member)))
#define BUILD_BUG_ON(c) _Static_assert(!(c), "BUILD_BUG_ON")
#define BUILD_BUG_ON_ZERO(e) ((int)(sizeof(struct { int:(-!!(e)); })))
#define __same_type(a, b) __builtin_types_compatible_p(__typeof__(a), __typeof__(b))
#define WARN_ON(c) ({ int __c = !!(c); if (__c) fprintf(stderr, "WARNING at %s:%d\n", __FILE__, __LINE__); __c; })
#define WARN_ON_ONCE(c) WARN_ON(c)
#define WARN(c, ...) ({ int __c = !!(c); if (__c) fprintf(stderr, __VA_ARGS__); __c; })
#define WARN_ONCE(c, ...) WARN(c, __VA_ARGS__)
#define BUG() abort()
#define BUG_ON(c) do { if (c) abort(); } while (0)

#undef min
#undef max
#define min(a, b) ({ __typeof__(a) __a = (a); __typeof__(b) __b = (b); __a < __b ? __a : __b; })
#define max(a, b) ({ __typeof__(a) __a = (a); __typeof__(b) __b = (b); __a > __b ? __a : __b; })
#define min3(a, b, c) min(min(a, b), c)
#define max3(a, b, c) max(max(a, b), c)
#define min_t(t, a, b) ({ t __a = (a); t __b = (b); __a < __b ? __a : __b; })
#define max_t(t, a, b) ({ t __a = (a); t __b = (b); __a > __b ? __a : __b; })
/* minmax.h's __clamp_once() and __clamp(), as the reference kernel has them. Not min(max()):
 * when a driver passes lo > hi (stts751 clamps a new minimum to its cached maximum), a value
 * below lo gives lo there, and min(max()) would give hi (found by judge.py --write). */
#define __ferry_clamp(tv, tl, th, v, lo, hi) ({ tv __cv = (v); tl __cl = (lo); th __ch = (hi); \
    __cv >= __ch ? __ch : (__cv <= __cl ? __cl : __cv); })
#define clamp(v, lo, hi) __ferry_clamp(__auto_type, __auto_type, __auto_type, v, lo, hi)
#define clamp_t(t, v, lo, hi) __ferry_clamp(t, t, t, v, lo, hi)
#define clamp_val(v, lo, hi) clamp_t(__typeof__(v), v, lo, hi)
#define swap(a, b) do { __typeof__(a) __t = (a); (a) = (b); (b) = __t; } while (0)
#define abs(x) __builtin_choose_expr(sizeof(x) == sizeof(long long), llabs(x), \
               __builtin_choose_expr(sizeof(x) == sizeof(long), labs(x), (abs)(x)))
#define abs_diff(a, b) ({ __typeof__(a) __a = (a); __typeof__(b) __b = (b); __a > __b ? __a - __b : __b - __a; })
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define DIV_ROUND_UP_ULL(n, d) DIV_ROUND_UP((unsigned long long)(n), (d))
#define DIV_ROUND_CLOSEST(x, divisor) ({ __typeof__(x) __x = x; __typeof__(divisor) __d = divisor; \
    (((__typeof__(x))-1) > 0 || ((__typeof__(divisor))-1) > 0 || (((__x) > 0) == ((__d) > 0))) ? \
    (((__x) + ((__d) / 2)) / (__d)) : (((__x) - ((__d) / 2)) / (__d)); })
#define DIV_ROUND_CLOSEST_ULL(x, d) ({ unsigned long long _tmp = (x) + (d) / 2; _tmp / (d); })
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))
#define rounddown(x, y) ((x) - ((x) % (y)))
#define round_up(x, y) ((((x) - 1) | ((__typeof__(x))((y) - 1))) + 1)
#define round_down(x, y) ((x) & ~((__typeof__(x))((y) - 1)))
#define IS_ALIGNED(x, a) (((x) & ((__typeof__(x))(a) - 1)) == 0)
#define ALIGN(x, a) (((x) + ((__typeof__(x))(a) - 1)) & ~((__typeof__(x))(a) - 1))
#define PTR_ALIGN(p, a) ((__typeof__(p))ALIGN((unsigned long)(p), (a)))
#define upper_32_bits(n) ((u32)(((n) >> 16) >> 16))
#define lower_32_bits(n) ((u32)((n) & 0xffffffff))
#define upper_16_bits(n) ((u16)((n) >> 16))
#define lower_16_bits(n) ((u16)((n) & 0xffff))
#define do_div(n, base) ({ u32 __base = (base); u32 __rem = (u32)((u64)(n) % __base); (n) = (u64)(n) / __base; __rem; })
static inline s64 div_s64(s64 a, s32 b) { return a / b; }
static inline s64 div_s64_rem(s64 a, s32 b, s32 *rem) { *rem = (s32)(a % b); return a / b; }
static inline u64 div_u64(u64 a, u32 b) { return a / b; }
static inline u64 div_u64_rem(u64 a, u32 b, u32 *rem) { *rem = (u32)(a % b); return a / b; }
static inline u64 div64_u64(u64 a, u64 b) { return a / b; }
static inline u64 div64_u64_rem(u64 a, u64 b, u64 *rem) { *rem = a % b; return a / b; }
static inline s64 div64_s64(s64 a, s64 b) { return a / b; }
static inline u64 mul_u64_u32_div(u64 a, u32 m, u32 d) { return (u64)(((unsigned __int128)a * m) / d); }
static inline u64 mul_u64_u32_shr(u64 a, u32 mul, unsigned int shift) { return (u64)(((unsigned __int128)a * mul) >> shift); }
static inline s32 sign_extend32(u32 value, int index) { u8 shift = 31 - index; return (s32)(value << shift) >> shift; }
static inline s64 sign_extend64(u64 value, int index) { u8 shift = 63 - index; return (s64)(value << shift) >> shift; }
static inline unsigned long hweight8(unsigned w) { return (unsigned long)__builtin_popcount(w & 0xff); }
static inline unsigned long hweight32(unsigned w) { return (unsigned long)__builtin_popcount(w); }
static inline unsigned long hweight_long(unsigned long w) { return (unsigned long)__builtin_popcountl(w); }
#define fls(x) ferry_fls(x)
static inline int ferry_fls(unsigned x) { return x ? 32 - __builtin_clz(x) : 0; }
static inline int fls64(u64 x) { return x ? 64 - __builtin_clzll(x) : 0; }
static inline unsigned long __ffs(unsigned long w) { return (unsigned long)__builtin_ctzl(w); }
static inline unsigned long __fls(unsigned long w) { return BITS_PER_LONG - 1 - (unsigned long)__builtin_clzl(w); }
#define ffs(x) __builtin_ffs(x)
/* ilog2(): a constant expression for a constant argument (drivers use it in static initializers),
 * and an int, as in include/linux/log2.h; __ilog2_u64(0) is fls64(0) - 1 = -1 */
static inline int ferry_ilog2(u64 n) { return n ? 63 - __builtin_clzll(n) : -1; }
#define ilog2(n) (__builtin_constant_p(n) ? ((n) < 2 ? 0 : 63 - __builtin_clzll(n)) : ferry_ilog2(n))
static inline bool is_power_of_2(unsigned long n) { return n != 0 && (n & (n - 1)) == 0; }
static inline unsigned long roundup_pow_of_two(unsigned long n) { return 1UL << fls64(n - 1); }
static inline u32 int_sqrt(unsigned long x) { unsigned long r = 0; while ((r + 1) * (r + 1) <= x) r++; return (u32)r; }
#define for_each_set_bit(bit, addr, size) \
    for ((bit) = 0; (bit) < (size); (bit)++) if (test_bit(bit, addr))
static inline bool test_bit(long nr, const volatile unsigned long *addr) { return (addr[nr / BITS_PER_LONG] >> (nr % BITS_PER_LONG)) & 1; }
static inline void set_bit(long nr, volatile unsigned long *addr) { addr[nr / BITS_PER_LONG] |= 1UL << (nr % BITS_PER_LONG); }
static inline void clear_bit(long nr, volatile unsigned long *addr) { addr[nr / BITS_PER_LONG] &= ~(1UL << (nr % BITS_PER_LONG)); }
static inline void __set_bit(long nr, volatile unsigned long *addr) { set_bit(nr, addr); }
static inline void __clear_bit(long nr, volatile unsigned long *addr) { clear_bit(nr, addr); }
static inline void assign_bit(long nr, volatile unsigned long *addr, bool v) { if (v) set_bit(nr, addr); else clear_bit(nr, addr); }

/* bitfield.h */
#define __bf_shf(x) (__builtin_ffsll(x) - 1)
#define FIELD_PREP(mask, val) (((__typeof__(mask))(val) << __bf_shf(mask)) & (mask))
#define FIELD_GET(mask, reg) ((__typeof__(mask))(((reg) & (mask)) >> __bf_shf(mask)))
#define FIELD_FIT(mask, val) (!((((__typeof__(mask))(val)) << __bf_shf(mask)) & ~(mask)))
#define FIELD_MAX(mask) ((__typeof__(mask))((mask) >> __bf_shf(mask)))

/* limits and units */
#define U8_MAX ((u8)~0U)
#define S8_MAX ((s8)(U8_MAX >> 1))
#define S8_MIN ((s8)(-S8_MAX - 1))
#define U16_MAX ((u16)~0U)
#define S16_MAX ((s16)(U16_MAX >> 1))
#define S16_MIN ((s16)(-S16_MAX - 1))
#define U32_MAX ((u32)~0U)
#define S32_MAX ((s32)(U32_MAX >> 1))
#define S32_MIN ((s32)(-S32_MAX - 1))
#define U64_MAX ((u64)~0ULL)
#define S64_MAX ((s64)(U64_MAX >> 1))
#define S64_MIN ((s64)(-S64_MAX - 1))
#define NANO  1000000000UL
#define NANOHZ_PER_HZ 1000000000UL
#define MICRO 1000000UL
#define MILLI 1000UL
#define KILO  1000UL
#define MEGA  1000000UL
#define GIGA  1000000000UL
#define TERA  1000000000000ULL
#define NSEC_PER_SEC  1000000000L
#define NSEC_PER_MSEC 1000000L
#define NSEC_PER_USEC 1000L
#define USEC_PER_SEC  1000000L
#define USEC_PER_MSEC 1000L
#define MSEC_PER_SEC  1000L
#define MILLIDEGREE_PER_DEGREE 1000
#define ABSOLUTE_ZERO_MILLICELSIUS -273150
#define PAGE_SIZE 4096

/* byte order (aarch64le) and unaligned access */
static inline u16 swab16(u16 x) { return __builtin_bswap16(x); }
static inline u32 swab32(u32 x) { return __builtin_bswap32(x); }
static inline u64 swab64(u64 x) { return __builtin_bswap64(x); }
#define cpu_to_le16(x) ((__le16)(u16)(x))
#define le16_to_cpu(x) ((u16)(__le16)(x))
#define cpu_to_le32(x) ((__le32)(u32)(x))
#define le32_to_cpu(x) ((u32)(__le32)(x))
#define cpu_to_be16(x) ((__be16)__builtin_bswap16((u16)(x)))
#define be16_to_cpu(x) swab16((u16)(__be16)(x))
#define cpu_to_be32(x) ((__be32)__builtin_bswap32((u32)(x)))
#define be32_to_cpu(x) swab32((u32)(__be32)(x))
#define cpu_to_be64(x) ((__be64)swab64((u64)(x)))
#define be64_to_cpu(x) swab64((u64)(__be64)(x))
#define le16_to_cpup(p) le16_to_cpu(*(const __le16 *)(p))
#define be16_to_cpup(p) be16_to_cpu(*(const __be16 *)(p))
#define le32_to_cpup(p) le32_to_cpu(*(const __le32 *)(p))
#define be32_to_cpup(p) be32_to_cpu(*(const __be32 *)(p))
static inline u16 get_unaligned_le16(const void *p) { const u8 *b = p; return (u16)(b[0] | b[1] << 8); }
static inline u16 get_unaligned_be16(const void *p) { const u8 *b = p; return (u16)(b[0] << 8 | b[1]); }
static inline u32 get_unaligned_le24(const void *p) { const u8 *b = p; return (u32)(b[0] | b[1] << 8 | b[2] << 16); }
static inline u32 get_unaligned_be24(const void *p) { const u8 *b = p; return (u32)(b[0] << 16 | b[1] << 8 | b[2]); }
static inline u32 get_unaligned_le32(const void *p) { const u8 *b = p; return (u32)b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24; }
static inline u32 get_unaligned_be32(const void *p) { const u8 *b = p; return (u32)b[0] << 24 | (u32)b[1] << 16 | (u32)b[2] << 8 | b[3]; }
static inline u64 get_unaligned_be64(const void *p) { return (u64)get_unaligned_be32(p) << 32 | get_unaligned_be32((const u8 *)p + 4); }
/* memchr_inv(): the first byte that is not c, or NULL; v6.8's result, without its 8-byte fast path */
static inline void *memchr_inv(const void *start, int c, size_t bytes)
{
    for (const u8 *b = start; bytes; b++, bytes--)
        if (*b != (u8)c)
            return (void *)b;
    return NULL;
}
static inline void put_unaligned_le16(u16 v, void *p) { u8 *b = p; b[0] = (u8)v; b[1] = (u8)(v >> 8); }
static inline void put_unaligned_be16(u16 v, void *p) { u8 *b = p; b[0] = (u8)(v >> 8); b[1] = (u8)v; }
static inline void put_unaligned_le24(u32 v, void *p) { u8 *b = p; b[0] = (u8)v; b[1] = (u8)(v >> 8); b[2] = (u8)(v >> 16); }
static inline void put_unaligned_be24(u32 v, void *p) { u8 *b = p; b[0] = (u8)(v >> 16); b[1] = (u8)(v >> 8); b[2] = (u8)v; }
static inline void put_unaligned_le32(u32 v, void *p) { u8 *b = p; for (int i = 0; i < 4; i++) b[i] = (u8)(v >> (8 * i)); }
static inline void put_unaligned_be32(u32 v, void *p) { u8 *b = p; for (int i = 0; i < 4; i++) b[i] = (u8)(v >> (24 - 8 * i)); }
#define get_unaligned(p) (*(p))
#define put_unaligned(v, p) (*(p) = (v))

/* ---- errors --------------------------------------------------------------------------- */
#define MAX_ERRNO 4095
#define ERESTARTSYS 512
#define EPROBE_DEFER 517
#define ENOTSUPP 524
#ifndef EREMOTEIO
#define EREMOTEIO 121
#endif
#ifndef ENODATA
#define ENODATA 61
#endif
#define IS_ERR_VALUE(x) unlikely((unsigned long)(void *)(x) >= (unsigned long)-MAX_ERRNO)
static inline void *ERR_PTR(long error) { return (void *)error; }
static inline long PTR_ERR(const void *ptr) { return (long)ptr; }
static inline bool IS_ERR(const void *ptr) { return IS_ERR_VALUE((unsigned long)ptr); }
static inline bool IS_ERR_OR_NULL(const void *ptr) { return !ptr || IS_ERR(ptr); }
static inline void *ERR_CAST(const void *ptr) { return (void *)ptr; }
static inline int PTR_ERR_OR_ZERO(const void *ptr) { return IS_ERR(ptr) ? (int)PTR_ERR(ptr) : 0; }

/* ---- printk (stderr; the judge compares sysfs, not log text) ------------------------- */
struct device;
const char *dev_name(const struct device *dev);
#define KERN_ERR ""
#define KERN_WARNING ""
#define KERN_INFO ""
#define KERN_DEBUG ""
static inline void ferry_no_printk(const char *fmt, ...) { (void)fmt; }   /* no_printk(): arguments used, nothing printed */
#define printk(...) fprintf(stderr, __VA_ARGS__)
#define pr_err(...) fprintf(stderr, __VA_ARGS__)
#define pr_warn(...) fprintf(stderr, __VA_ARGS__)
#define pr_info(...) fprintf(stderr, __VA_ARGS__)
#define pr_notice(...) fprintf(stderr, __VA_ARGS__)
#define pr_debug(...) do { if (0) ferry_no_printk(__VA_ARGS__); } while (0)
#define pr_err_once pr_err
#define pr_warn_once pr_warn
#define pr_err_ratelimited pr_err
#define ferry_dev_print(dev, ...) do { fprintf(stderr, "%s: ", dev_name(dev)); fprintf(stderr, __VA_ARGS__); } while (0)
#define dev_err(dev, ...) ferry_dev_print(dev, __VA_ARGS__)
#define dev_warn(dev, ...) ferry_dev_print(dev, __VA_ARGS__)
#define dev_info(dev, ...) ferry_dev_print(dev, __VA_ARGS__)
#define dev_notice(dev, ...) ferry_dev_print(dev, __VA_ARGS__)
#define dev_dbg(dev, ...) do { (void)(dev); if (0) ferry_no_printk(__VA_ARGS__); } while (0)
#define dev_vdbg dev_dbg
#define dev_err_once dev_err
#define dev_dbg_once dev_dbg
#define sysfs_attr_init(a) do { } while (0)
#define dev_warn_once dev_warn
#define dev_info_once dev_info
#define dev_err_ratelimited dev_err
#define dev_warn_ratelimited dev_warn
#define dev_info_ratelimited dev_info
#define dev_crit dev_err
#define dev_alert dev_err
#define dev_emerg dev_err
int dev_err_probe(const struct device *dev, int err, const char *fmt, ...) __printf(3, 4);
#define dev_warn_probe(dev, err, ...) dev_err_probe(dev, err, __VA_ARGS__)

/* ---- memory (process lifetime: devm_* is never freed) --------------------------------- */
#define GFP_KERNEL 0u
#define GFP_ATOMIC 0u
#define __GFP_ZERO 1u
void *kmalloc(size_t size, gfp_t flags);
void *kzalloc(size_t size, gfp_t flags);
void *kcalloc(size_t n, size_t size, gfp_t flags);
void *kmalloc_array(size_t n, size_t size, gfp_t flags);
void *kmemdup(const void *src, size_t len, gfp_t gfp);
char *kstrdup(const char *s, gfp_t gfp);
char *kasprintf(gfp_t gfp, const char *fmt, ...) __printf(2, 3);
void kfree(const void *p);
#define kvfree kfree
#define kvzalloc kzalloc
#define kfree_sensitive kfree
void *devm_kmalloc(struct device *dev, size_t size, gfp_t gfp);
void *devm_kzalloc(struct device *dev, size_t size, gfp_t gfp);
void *devm_kcalloc(struct device *dev, size_t n, size_t size, gfp_t gfp);
void *devm_kmalloc_array(struct device *dev, size_t n, size_t size, gfp_t gfp);
void *devm_krealloc_array(struct device *dev, void *p, size_t n, size_t size, gfp_t gfp);
void *devm_kmemdup(struct device *dev, const void *src, size_t len, gfp_t gfp);
char *devm_kstrdup(struct device *dev, const char *s, gfp_t gfp);
char *devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...) __printf(3, 4);
void devm_kfree(struct device *dev, const void *p);
int devm_add_action(struct device *dev, void (*action)(void *), void *data);
int devm_add_action_or_reset(struct device *dev, void (*action)(void *), void *data);
void devres_release_all(struct device *dev);
#define kzalloc_obj(p, gfp) kzalloc(sizeof(*(p)), gfp)
#define devm_kzalloc_obj(dev, p, gfp) devm_kzalloc(dev, sizeof(*(p)), gfp)
#define struct_size(p, member, n) (sizeof(*(p)) + sizeof(*(p)->member) * (n))
#define flex_array_size(p, member, n) (sizeof(*(p)->member) * (n))
#define size_mul(a, b) ((a) * (b))
#define array_size(a, b) ((a) * (b))

/* ---- strings and parsing ---------------------------------------------------------------- */
int kstrtoint(const char *s, unsigned int base, int *res);
int kstrtouint(const char *s, unsigned int base, unsigned int *res);
int kstrtol(const char *s, unsigned int base, long *res);
int kstrtoul(const char *s, unsigned int base, unsigned long *res);
int kstrtoll(const char *s, unsigned int base, long long *res);
int kstrtoull(const char *s, unsigned int base, unsigned long long *res);
int kstrtou8(const char *s, unsigned int base, u8 *res);
int kstrtou16(const char *s, unsigned int base, u16 *res);
int kstrtos32(const char *s, unsigned int base, s32 *res);
static inline int kstrtos64(const char *s, unsigned int base, s64 *res) { return kstrtoll(s, base, (long long *)res); }
static inline int kstrtou64(const char *s, unsigned int base, u64 *res) { return kstrtoull(s, base, (unsigned long long *)res); }
/* lib/string.c */
static inline char *strreplace(char *str, char old, char new)
{
    char *s = str;

    for (; *s; ++s)
        if (*s == old)
            *s = new;
    return s;
}
int kstrtou32(const char *s, unsigned int base, u32 *res);
int kstrtobool(const char *s, bool *res);
int kstrtos16(const char *s, unsigned int base, s16 *res);
int kstrtos8(const char *s, unsigned int base, s8 *res);
int sysfs_emit(char *buf, const char *fmt, ...) __printf(2, 3);
int sysfs_emit_at(char *buf, int at, const char *fmt, ...) __printf(3, 4);
int scnprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
bool sysfs_streq(const char *s1, const char *s2);
/* str_has_prefix(): v6.8 include/linux/string.h, the prefix's length if str starts with it, else 0 */
static inline size_t str_has_prefix(const char *str, const char *prefix)
{
    size_t len = strlen(prefix);
    return strncmp(str, prefix, len) == 0 ? len : 0;
}
int match_string(const char * const *array, size_t n, const char *string);
int __sysfs_match_string(const char * const *array, size_t n, const char *str);
#define sysfs_match_string(a, s) __sysfs_match_string(a, ARRAY_SIZE(a), s)
char *get_options(const char *str, int nints, int *ints);
unsigned long long simple_strtoull(const char *cp, char **endp, unsigned int base);
unsigned long simple_strtoul(const char *cp, char **endp, unsigned int base);
long simple_strtol(const char *cp, char **endp, unsigned int base);
int get_option(char **str, int *pint);
#define strscpy(d, s, n) ((ssize_t)strlcpy(d, s, n))

/* ---- time ------------------------------------------------------------------------------- */
#define HZ 1000                       /* the judge kernel's CONFIG_HZ */
#define MAX_JIFFY_OFFSET ((LONG_MAX >> 1) - 1)
unsigned long ferry_jiffies(void);
#define jiffies ferry_jiffies()
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)
#define time_after_eq(a, b) ((long)((a) - (b)) >= 0)
#define time_before_eq(a, b) time_after_eq(b, a)
#define time_is_after_jiffies(a) time_before(jiffies, a)
#define time_is_before_jiffies(a) time_after(jiffies, a)
static inline unsigned long msecs_to_jiffies(unsigned int m) { return m; }
static inline unsigned long usecs_to_jiffies(unsigned int u) { return (u + 999) / 1000; }
static inline unsigned int jiffies_to_msecs(unsigned long j) { return (unsigned int)j; }
static inline unsigned int jiffies_to_usecs(unsigned long j) { return (unsigned int)j * 1000; }
s64 ktime_get_ns(void);
static inline ktime_t ktime_get(void) { return ktime_get_ns(); }
static inline ktime_t ktime_get_boottime(void) { return ktime_get_ns(); }
static inline s64 ktime_get_real_ns(void) { return ktime_get_ns(); }
static inline s64 ktime_to_ns(ktime_t t) { return t; }
static inline ktime_t ms_to_ktime(u64 ms) { return (ktime_t)ms * 1000000; }
static inline ktime_t us_to_ktime(u64 us) { return (ktime_t)us * 1000; }
static inline ktime_t ns_to_ktime(u64 ns) { return (ktime_t)ns; }
static inline s64 ktime_to_us(ktime_t t) { return t / 1000; }
static inline s64 ktime_to_ms(ktime_t t) { return t / 1000000; }
static inline ktime_t ktime_add_us(ktime_t t, u64 us) { return t + (ktime_t)us * 1000; }
static inline ktime_t ktime_add_ms(ktime_t t, u64 ms) { return t + (ktime_t)ms * 1000000; }
static inline ktime_t ktime_sub(ktime_t a, ktime_t b) { return a - b; }
static inline s64 ktime_us_delta(ktime_t a, ktime_t b) { return (a - b) / 1000; }
static inline s64 ktime_ms_delta(ktime_t a, ktime_t b) { return (a - b) / 1000000; }
static inline int ktime_compare(ktime_t a, ktime_t b) { return a < b ? -1 : a > b; }
static inline bool ktime_after(ktime_t a, ktime_t b) { return a > b; }
static inline bool ktime_before(ktime_t a, ktime_t b) { return a < b; }
void msleep(unsigned int msecs);
static inline long schedule_timeout_interruptible(long timeout) { msleep((unsigned int)timeout); return 0; }
static inline long schedule_timeout_uninterruptible(long timeout) { msleep((unsigned int)timeout); return 0; }
unsigned long msleep_interruptible(unsigned int msecs);
void usleep_range(unsigned long min, unsigned long max);
void udelay(unsigned long usecs);
#define ndelay(n) udelay(((n) + 999) / 1000)
#define mdelay(n) msleep(n)
#define fsleep(us) usleep_range(us, us)
#define ssleep(s) msleep((s) * 1000)

/* ---- locks, waiting --------------------------------------------------------------------- */
struct mutex { pthread_mutex_t m; };
#define DEFINE_MUTEX(name) struct mutex name = { PTHREAD_RMUTEX_INITIALIZER }
void mutex_init(struct mutex *l);
static inline void mutex_lock(struct mutex *l) { pthread_mutex_lock(&l->m); }
static inline int mutex_lock_interruptible(struct mutex *l) { mutex_lock(l); return 0; }
static inline void mutex_unlock(struct mutex *l) { pthread_mutex_unlock(&l->m); }
static inline int mutex_trylock(struct mutex *l) { return pthread_mutex_trylock(&l->m) == 0; }
static inline void mutex_destroy(struct mutex *l) { (void)l; }
static inline int devm_mutex_init(struct device *dev, struct mutex *l) { (void)dev; mutex_init(l); return 0; }
#define lockdep_assert_held(l) do { } while (0)
typedef struct mutex spinlock_t;
#define DEFINE_SPINLOCK(name) DEFINE_MUTEX(name)
#define spin_lock_init(l) mutex_init(l)
#define spin_lock(l) mutex_lock(l)
#define spin_unlock(l) mutex_unlock(l)
#define spin_lock_irq(l) mutex_lock(l)
#define spin_unlock_irq(l) mutex_unlock(l)
#define spin_lock_irqsave(l, f) do { (void)(f); mutex_lock(l); } while (0)
#define spin_unlock_irqrestore(l, f) do { (void)(f); mutex_unlock(l); } while (0)
/* cleanup.h: guard(mutex)(&lock) and scoped_guard */
static inline void ferry_guard_unlock(struct mutex **l) { if (*l) mutex_unlock(*l); }
static inline struct mutex *ferry_guard_lock(struct mutex *l) { mutex_lock(l); return l; }
#define __ferry_cat2(a, b) a##b
#define __ferry_cat(a, b) __ferry_cat2(a, b)
#define guard(type) struct mutex *__ferry_cat(__guard_, __COUNTER__) __attribute__((cleanup(ferry_guard_unlock))) = ferry_guard_lock
#define scoped_guard(type, l) \
    for (struct mutex *__sg __attribute__((cleanup(ferry_guard_unlock))) = ferry_guard_lock(l), *__once = (struct mutex *)1; __once; __once = NULL)
#define __free(f) __attribute__((cleanup(__ferry_free_##f)))
static inline void __ferry_free_kfree(void *p) { kfree(*(void **)p); }
#define no_free_ptr(p) ({ __typeof__(p) __p = (p); (p) = NULL; __p; })
#define return_ptr(p) return no_free_ptr(p)

struct completion { pthread_mutex_t m; pthread_cond_t c; unsigned done; };
void init_completion(struct completion *x);
#define reinit_completion(x) ((x)->done = 0)
void complete(struct completion *x);
unsigned long wait_for_completion_timeout(struct completion *x, unsigned long timeout);
long wait_for_completion_interruptible_timeout(struct completion *x, unsigned long timeout);
typedef struct { int unused; } wait_queue_head_t;
#define init_waitqueue_head(q) do { (void)(q); } while (0)
#define wake_up(q) do { (void)(q); } while (0)
#define wake_up_interruptible(q) do { (void)(q); } while (0)
/* polled: no interrupts here (a driver bound through new_device has none on Linux either) */
#define wait_event_timeout(wq, cond, timeout) ({ \
    long __left = (long)(timeout); while (!(cond) && __left > 0) { msleep(1); __left--; } \
    (cond) ? (__left > 0 ? __left : 1) : 0; })
#define wait_event_interruptible_timeout(wq, cond, timeout) wait_event_timeout(wq, cond, timeout)
/* include/linux/iopoll.h, as in Linux v6.8 */
#define read_poll_timeout(op, val, cond, sleep_us, timeout_us, sleep_before_read, args...) ({ \
    u64 __timeout_us = (timeout_us); \
    unsigned long __sleep_us = (sleep_us); \
    ktime_t __timeout = ktime_add_us(ktime_get(), __timeout_us); \
    if (sleep_before_read && __sleep_us) \
        usleep_range((__sleep_us >> 2) + 1, __sleep_us); \
    for (;;) { \
        (val) = op(args); \
        if (cond) \
            break; \
        if (__timeout_us && ktime_compare(ktime_get(), __timeout) > 0) { \
            (val) = op(args); \
            break; \
        } \
        if (__sleep_us) \
            usleep_range((__sleep_us >> 2) + 1, __sleep_us); \
    } \
    (cond) ? 0 : -ETIMEDOUT; })
#define readx_poll_timeout(op, addr, val, cond, sleep_us, timeout_us) \
    read_poll_timeout(op, val, cond, sleep_us, timeout_us, false, addr)

/* workqueue.h: each work item runs on its own thread, at its time (shim/src/work.c) */
struct ferry_work;
struct work_struct { void (*func)(struct work_struct *); struct ferry_work *fw; };
struct delayed_work { struct work_struct work; };
struct workqueue_struct { int unused; };
extern struct workqueue_struct *system_wq;
#define INIT_WORK(w, f) do { (w)->func = (f); (w)->fw = NULL; } while (0)
#define INIT_DELAYED_WORK(d, f) INIT_WORK(&(d)->work, f)
#define to_delayed_work(w) container_of(w, struct delayed_work, work)
bool ferry_queue_work(struct work_struct *w, unsigned long delay, bool modify);
bool ferry_cancel_work(struct work_struct *w, bool wait);
void flush_work(struct work_struct *w);
static inline bool schedule_work(struct work_struct *w) { return ferry_queue_work(w, 0, false); }
static inline bool queue_work(struct workqueue_struct *q, struct work_struct *w) { (void)q; return ferry_queue_work(w, 0, false); }
static inline bool schedule_delayed_work(struct delayed_work *d, unsigned long delay) { return ferry_queue_work(&d->work, delay, false); }
static inline bool queue_delayed_work(struct workqueue_struct *q, struct delayed_work *d, unsigned long delay) { (void)q; return ferry_queue_work(&d->work, delay, false); }
static inline bool mod_delayed_work(struct workqueue_struct *q, struct delayed_work *d, unsigned long delay) { (void)q; return ferry_queue_work(&d->work, delay, true); }
static inline bool cancel_work_sync(struct work_struct *w) { return ferry_cancel_work(w, true); }
static inline bool cancel_delayed_work(struct delayed_work *d) { return ferry_cancel_work(&d->work, false); }
static inline bool cancel_delayed_work_sync(struct delayed_work *d) { return ferry_cancel_work(&d->work, true); }
static inline bool flush_delayed_work(struct delayed_work *d) { flush_work(&d->work); return true; }
static inline int devm_delayed_work_autocancel(struct device *dev, struct delayed_work *d, void (*f)(struct work_struct *)) { (void)dev; INIT_DELAYED_WORK(d, f); return 0; }

typedef struct { int counter; } atomic_t;
#define ATOMIC_INIT(i) { (i) }
#define atomic_read(v) READ_ONCE((v)->counter)
#define atomic_set(v, i) WRITE_ONCE((v)->counter, (i))
#define atomic_inc(v) __atomic_add_fetch(&(v)->counter, 1, __ATOMIC_SEQ_CST)
#define atomic_dec(v) __atomic_sub_fetch(&(v)->counter, 1, __ATOMIC_SEQ_CST)

/* ---- the device model ----------------------------------------------------------------- */
struct fwnode_handle;
/* dev_fwnode() of a new_device client is NULL: what v6.8's fwnode calls return for one */
static inline int fwnode_irq_get_byname(const struct fwnode_handle *f, const char *name) { (void)f; (void)name; return -EINVAL; }
struct device_node { const char *name; const char *full_name; };   /* never one here */
static inline void of_node_put(const struct device_node *n) { (void)n; }
struct attribute_group;
struct kobject { int unused; };      /* first in struct device: kobj_to_dev() is a cast */
struct dev_pm_ops {
    int (*prepare)(struct device *dev);
    void (*complete)(struct device *dev);
    int (*suspend)(struct device *dev);
    int (*resume)(struct device *dev);
    int (*freeze)(struct device *dev);
    int (*thaw)(struct device *dev);
    int (*poweroff)(struct device *dev);
    int (*restore)(struct device *dev);
    int (*suspend_late)(struct device *dev);
    int (*resume_early)(struct device *dev);
    int (*suspend_noirq)(struct device *dev);
    int (*resume_noirq)(struct device *dev);
    int (*runtime_suspend)(struct device *dev);
    int (*runtime_resume)(struct device *dev);
    int (*runtime_idle)(struct device *dev);
};
struct of_device_id { char name[32]; char type[32]; char compatible[128]; const void *data; };
struct acpi_device_id { char id[16]; kernel_ulong_t driver_data; u32 cls; u32 cls_msk; };
struct device_driver {
    const char *name;
    const struct of_device_id *of_match_table;
    const struct acpi_device_id *acpi_match_table;
    const struct dev_pm_ops *pm;
    int probe_type;
    const struct attribute_group **dev_groups;
};
enum probe_type { PROBE_DEFAULT_STRATEGY, PROBE_PREFER_ASYNCHRONOUS, PROBE_FORCE_SYNCHRONOUS };
/* set_mask_bits(): v6.8's compare-and-exchange loop */
#define set_mask_bits(ptr, mask, bits) ({ \
    const typeof(*(ptr)) __mask = (mask), __bits = (bits); \
    typeof(*(ptr)) __old = __atomic_load_n(ptr, __ATOMIC_RELAXED), __new; \
    do { __new = (__old & ~__mask) | __bits; } \
    while (!__atomic_compare_exchange_n(ptr, &__old, __new, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)); \
    __new; })
/* runtime PM state (struct dev_pm_info): set up on first use, see shim/src/pm.c */
struct dev_pm_info {
    bool initialized;
    int usage_count;
    int disable_depth;
    int runtime_status;
    int last_status;
    int runtime_error;
    bool use_autosuspend;
    int autosuspend_delay;
    u64 last_busy;
    u64 timer_expires;
    bool timer_autosuspends;
    bool deferred_resume;
    bool idle_notification;
    bool request_pending;
    int request;
    struct work_struct work;            /* the pm_wq request */
    struct delayed_work timer;          /* the suspend hrtimer */
};

struct ferry_devres;

struct device {
    struct kobject kobj;
    struct dev_pm_info power;
    struct ferry_devres *devres;        /* devm actions, newest first */
    const char *ferry_dir;              /* its sysfs directory, once it has one */
    struct device *parent;
    const char *init_name;
    char name[32];                  /* dev_name() */
    void *driver_data;
    void *platform_data;
    struct device_node *of_node;
    struct fwnode_handle *fwnode;
    struct device_driver *driver;
    const struct attribute_group **groups;
};
static inline void *dev_get_drvdata(const struct device *dev) { return dev->driver_data; }
static inline void dev_set_drvdata(struct device *dev, void *data) { dev->driver_data = data; }
static inline void *dev_get_platdata(const struct device *dev) { return dev->platform_data; }
static inline struct fwnode_handle *dev_fwnode(const struct device *dev) { return dev->fwnode; }
static inline struct device_node *dev_of_node(const struct device *dev) { return dev->of_node; }
/* no firmware node: a device made through new_device has none on Linux either */
static inline const void *device_get_match_data(const struct device *dev) { (void)dev; return NULL; }
static inline int device_property_read_u32(const struct device *d, const char *p, u32 *v) { (void)d; (void)p; (void)v; return -EINVAL; }
static inline int device_property_read_u32_array(const struct device *d, const char *p, u32 *v, size_t n) { (void)d; (void)p; (void)v; (void)n; return -EINVAL; }
static inline int device_property_read_u16_array(const struct device *d, const char *p, u16 *v, size_t n) { (void)d; (void)p; (void)v; (void)n; return -EINVAL; }
static inline int device_property_read_u8(const struct device *d, const char *p, u8 *v) { (void)d; (void)p; (void)v; return -EINVAL; }
static inline int device_property_read_string(const struct device *d, const char *p, const char **v) { (void)d; (void)p; (void)v; return -EINVAL; }
static inline int device_property_read_string_array(const struct device *d, const char *p, const char **v, size_t n) { (void)d; (void)p; (void)v; (void)n; return -EINVAL; }
static inline bool device_property_read_bool(const struct device *d, const char *p) { (void)d; (void)p; return false; }
static inline bool device_property_present(const struct device *d, const char *p) { (void)d; (void)p; return false; }
static inline int device_property_match_string(const struct device *d, const char *p, const char *s) { (void)d; (void)p; (void)s; return -EINVAL; }
static inline bool device_is_compatible(const struct device *d, const char *c) { (void)d; (void)c; return false; }
static inline int device_init_wakeup(struct device *d, bool e) { (void)d; (void)e; return 0; }
static inline int device_set_wakeup_capable(struct device *d, bool e) { (void)d; (void)e; return 0; }
static inline int device_may_wakeup(struct device *d) { (void)d; return 0; }
#define of_match_ptr(p) (p)
#define ACPI_PTR(p) (NULL)             /* no ACPI: a new_device client has no ACPI companion */
#define ACPI_HANDLE(dev) ((void *)NULL)
static inline bool has_acpi_companion(struct device *dev) { (void)dev; return false; }
static inline const struct acpi_device_id *acpi_match_device(const struct acpi_device_id *ids, const struct device *d) { (void)ids; (void)d; return NULL; }
#define pm_ptr(p) (p)
#define pm_sleep_ptr(p) (p)
static inline bool of_device_is_compatible(const struct device_node *n, const char *c) { (void)n; (void)c; return false; }
static inline int of_property_read_u32(const struct device_node *n, const char *p, u32 *v) { (void)n; (void)p; (void)v; return -EINVAL; }
static inline bool of_property_read_bool(const struct device_node *n, const char *p) { (void)n; (void)p; return false; }
static inline int of_property_read_u8(const struct device_node *n, const char *p, u8 *v) { (void)n; (void)p; (void)v; return -EINVAL; }
static inline int of_property_read_s32(const struct device_node *n, const char *p, s32 *v) { (void)n; (void)p; (void)v; return -EINVAL; }
static inline int of_property_read_string(const struct device_node *n, const char *p, const char **v) { (void)n; (void)p; (void)v; return -EINVAL; }
static inline bool of_device_is_available(const struct device_node *n) { (void)n; return false; }
#define for_each_child_of_node(parent, child) for ((child) = NULL, (void)(parent); (child); )
static inline const void *of_device_get_match_data(const struct device *d) { (void)d; return NULL; }
static inline const struct of_device_id *of_match_device(const struct of_device_id *m, const struct device *d) { (void)m; (void)d; return NULL; }

/* power management, regulators, GPIOs, clocks, IRQs: none on a new_device-bound client */
#define SYSTEM_SLEEP_PM_OPS(s, r) .suspend = s, .resume = r, .freeze = s, .thaw = r, .poweroff = s, .restore = r,
#define SET_SYSTEM_SLEEP_PM_OPS(s, r) SYSTEM_SLEEP_PM_OPS(s, r)
#define RUNTIME_PM_OPS(s, r, i) .runtime_suspend = s, .runtime_resume = r, .runtime_idle = i,
#define SET_RUNTIME_PM_OPS(s, r, i) RUNTIME_PM_OPS(s, r, i)
#define SIMPLE_DEV_PM_OPS(name, s, r) const struct dev_pm_ops name = { SYSTEM_SLEEP_PM_OPS(s, r) }
#define DEFINE_SIMPLE_DEV_PM_OPS(name, s, r) const struct dev_pm_ops name = { SYSTEM_SLEEP_PM_OPS(s, r) }
#define EXPORT_SIMPLE_DEV_PM_OPS(name, s, r) DEFINE_SIMPLE_DEV_PM_OPS(name, s, r)
#define EXPORT_NS_SIMPLE_DEV_PM_OPS(name, s, r, ns) DEFINE_SIMPLE_DEV_PM_OPS(name, s, r)
#define EXPORT_NS_GPL_SIMPLE_DEV_PM_OPS(name, s, r, ns) DEFINE_SIMPLE_DEV_PM_OPS(name, s, r)
#define EXPORT_NS_GPL_DEV_PM_OPS(name, ns) const struct dev_pm_ops name
int pm_runtime_force_suspend(struct device *dev);
int pm_runtime_force_resume(struct device *dev);
#define DEFINE_RUNTIME_DEV_PM_OPS(name, s, r, i) \
    const struct dev_pm_ops name = { SYSTEM_SLEEP_PM_OPS(pm_runtime_force_suspend, pm_runtime_force_resume) RUNTIME_PM_OPS(s, r, i) }
#define EXPORT_GPL_RUNTIME_DEV_PM_OPS(name, s, r, i) DEFINE_RUNTIME_DEV_PM_OPS(name, s, r, i)
#define EXPORT_RUNTIME_DEV_PM_OPS(name, s, r, i) DEFINE_RUNTIME_DEV_PM_OPS(name, s, r, i)
#define EXPORT_NS_RUNTIME_DEV_PM_OPS(name, s, r, i, ns) DEFINE_RUNTIME_DEV_PM_OPS(name, s, r, i)
#define EXPORT_NS_GPL_RUNTIME_DEV_PM_OPS(name, s, r, i, ns) DEFINE_RUNTIME_DEV_PM_OPS(name, s, r, i)
#define UNIVERSAL_DEV_PM_OPS(name, s, r, i) const struct dev_pm_ops name = { SYSTEM_SLEEP_PM_OPS(s, r) RUNTIME_PM_OPS(s, r, i) }

/* runtime PM: drivers/base/power/runtime.c's rules, in shim/src/pm.c */
int __pm_runtime_idle(struct device *dev, int rpmflags);
int __pm_runtime_suspend(struct device *dev, int rpmflags);
int __pm_runtime_resume(struct device *dev, int rpmflags);
int __pm_runtime_set_status(struct device *dev, unsigned int status);
void pm_runtime_enable(struct device *dev);
void __pm_runtime_disable(struct device *dev, bool check_resume);
void pm_runtime_set_autosuspend_delay(struct device *dev, int delay);
void __pm_runtime_use_autosuspend(struct device *dev, bool use);
void pm_runtime_get_noresume(struct device *dev);
void pm_runtime_put_noidle(struct device *dev);
void pm_runtime_mark_last_busy(struct device *dev);
u64 pm_runtime_autosuspend_expiration(struct device *dev);
bool pm_runtime_suspended(struct device *dev);
bool pm_runtime_active(struct device *dev);
bool pm_runtime_status_suspended(struct device *dev);
int devm_pm_runtime_enable(struct device *dev);
void ferry_pm_settle(struct device *dev);
#define RPM_ASYNC 0x01
#define RPM_NOWAIT 0x02
#define RPM_GET_PUT 0x04
#define RPM_AUTO 0x08
enum rpm_status { RPM_INVALID = -1, RPM_ACTIVE = 0, RPM_RESUMING, RPM_SUSPENDED, RPM_SUSPENDING };
static inline int pm_runtime_get_sync(struct device *d) { return __pm_runtime_resume(d, RPM_GET_PUT); }
static inline int pm_runtime_get(struct device *d) { return __pm_runtime_resume(d, RPM_GET_PUT | RPM_ASYNC); }
static inline int pm_runtime_resume(struct device *d) { return __pm_runtime_resume(d, 0); }
static inline int pm_runtime_resume_and_get(struct device *d)
{
    int ret = __pm_runtime_resume(d, RPM_GET_PUT);

    if (ret < 0) {
        pm_runtime_put_noidle(d);
        return ret;
    }
    return 0;
}
static inline int pm_runtime_put(struct device *d) { return __pm_runtime_idle(d, RPM_GET_PUT | RPM_ASYNC); }
static inline int pm_runtime_put_sync(struct device *d) { return __pm_runtime_idle(d, RPM_GET_PUT); }
static inline int pm_runtime_put_sync_suspend(struct device *d) { return __pm_runtime_suspend(d, RPM_GET_PUT); }
static inline int pm_runtime_put_autosuspend(struct device *d) { return __pm_runtime_suspend(d, RPM_GET_PUT | RPM_ASYNC | RPM_AUTO); }
static inline int pm_runtime_put_sync_autosuspend(struct device *d) { return __pm_runtime_suspend(d, RPM_GET_PUT | RPM_AUTO); }
static inline int pm_runtime_suspend(struct device *d) { return __pm_runtime_suspend(d, 0); }
static inline int pm_runtime_autosuspend(struct device *d) { return __pm_runtime_suspend(d, RPM_AUTO); }
static inline int pm_runtime_idle(struct device *d) { return __pm_runtime_idle(d, 0); }
static inline int pm_request_idle(struct device *d) { return __pm_runtime_idle(d, RPM_ASYNC); }
static inline int pm_request_autosuspend(struct device *d) { return __pm_runtime_suspend(d, RPM_ASYNC | RPM_AUTO); }
static inline int pm_runtime_set_active(struct device *d) { return __pm_runtime_set_status(d, RPM_ACTIVE); }
static inline int pm_runtime_set_suspended(struct device *d) { return __pm_runtime_set_status(d, RPM_SUSPENDED); }
static inline void pm_runtime_disable(struct device *d) { __pm_runtime_disable(d, true); }
static inline void pm_runtime_use_autosuspend(struct device *d) { __pm_runtime_use_autosuspend(d, true); }
static inline void pm_runtime_dont_use_autosuspend(struct device *d) { __pm_runtime_use_autosuspend(d, false); }
static inline void pm_runtime_irq_safe(struct device *d) { (void)d; }
static inline void pm_runtime_no_callbacks(struct device *d) { (void)d; }
struct dentry;
/* the file operations a debugfs file names: compiled, never served */
typedef long long loff_t;
struct inode;
struct file { void *private_data; loff_t f_pos; };
struct file_operations {
    struct module *owner;
    loff_t (*llseek)(struct file *, loff_t, int);
    ssize_t (*read)(struct file *, char __user *, size_t, loff_t *);
    ssize_t (*write)(struct file *, const char __user *, size_t, loff_t *);
    int (*open)(struct inode *, struct file *);
};
static inline loff_t noop_llseek(struct file *f, loff_t o, int w) { (void)o; (void)w; return f->f_pos; }
static inline int simple_open(struct inode *i, struct file *f) { (void)i; (void)f; return 0; }
static inline ssize_t simple_read_from_buffer(void __user *to, size_t count, loff_t *ppos, const void *from,
    size_t available)
{
    loff_t pos = *ppos;

    if (pos < 0)
        return -EINVAL;
    if ((size_t)pos >= available || !count)
        return 0;
    if (count > available - pos)
        count = available - pos;
    memcpy(to, (const char *)from + pos, count);
    *ppos = pos + count;
    return count;
}
#define DEFINE_DEBUGFS_ATTRIBUTE(fops, get, set, fmt) static const struct file_operations fops = { .owner = THIS_MODULE }
#ifdef CONFIG_DEBUG_FS
/* built with debugfs, as the reference kernel is (only the PMBus core: its debugfs setup reads the
 * chip): directories and files are created, and nothing serves them */
static inline struct dentry *debugfs_create_dir(const char *n, struct dentry *p)
{ static char dir; (void)n; (void)p; return (struct dentry *)&dir; }
#define debugfs_create_file(n, m, p, d, f) ((void)(d), (void)(f), debugfs_create_dir(n, p))
#else
static inline struct dentry *debugfs_create_dir(const char *n, struct dentry *p) { (void)n; (void)p; return ERR_PTR(-ENODEV); }
#define debugfs_create_file(n, m, p, d, f) ((void)(d), ERR_PTR(-ENODEV))
#endif
static inline void debugfs_remove_recursive(struct dentry *d) { (void)d; }
struct thermal_cooling_device { void *devdata; };
struct thermal_cooling_device_ops {
    int (*get_max_state)(struct thermal_cooling_device *, unsigned long *);
    int (*get_cur_state)(struct thermal_cooling_device *, unsigned long *);
    int (*set_cur_state)(struct thermal_cooling_device *, unsigned long);
};
static inline struct thermal_cooling_device *devm_thermal_of_cooling_device_register(struct device *d, struct device_node *n,
    const char *t, void *data, const struct thermal_cooling_device_ops *ops)
{ (void)d; (void)n; (void)t; (void)data; (void)ops; return ERR_PTR(-ENODEV); }
/* thermal zones: registration finds no zone, as v6.8's thermal_of_zone_register() does on a system
 * without a devicetree "thermal-zones" node (PMBus core then goes on without one) */
struct thermal_zone_device;
struct thermal_zone_device_ops { int (*get_temp)(struct thermal_zone_device *, int *); };
static inline void *thermal_zone_device_priv(struct thermal_zone_device *tz) { (void)tz; return NULL; }
static inline struct thermal_zone_device *devm_thermal_of_zone_register(struct device *d, int id, void *data,
    const struct thermal_zone_device_ops *ops)
{ (void)d; (void)id; (void)data; (void)ops; return ERR_PTR(-ENODEV); }
struct regulator { int unused; };
static inline struct regulator *devm_regulator_get(struct device *d, const char *id) { (void)d; (void)id; static struct regulator r; return &r; }
static inline struct regulator *devm_regulator_get_optional(struct device *d, const char *id) { (void)d; (void)id; return ERR_PTR(-ENODEV); }
static inline int devm_regulator_get_enable(struct device *d, const char *id) { (void)d; (void)id; return 0; }
static inline int devm_regulator_get_enable_optional(struct device *d, const char *id) { (void)d; (void)id; return 0; }
static inline int devm_regulator_get_enable_read_voltage(struct device *d, const char *id) { (void)d; (void)id; return -ENODEV; }
static inline int regulator_enable(struct regulator *r) { (void)r; return 0; }
static inline int regulator_disable(struct regulator *r) { (void)r; return 0; }
static inline int regulator_get_voltage(struct regulator *r) { (void)r; return -EINVAL; }
struct regulator_bulk_data { const char *supply; struct regulator *consumer; };
static inline int devm_regulator_bulk_get(struct device *d, int n, struct regulator_bulk_data *c) { (void)d; (void)n; (void)c; return 0; }
static inline int devm_regulator_bulk_get_enable(struct device *d, int n, const char * const *id) { (void)d; (void)n; (void)id; return 0; }
static inline void regulator_bulk_set_supply_names(struct regulator_bulk_data *c, const char *const *names, unsigned int n)
{ for (unsigned int i = 0; i < n; i++) c[i].supply = names[i]; }
static inline int regulator_bulk_enable(int n, struct regulator_bulk_data *c) { (void)n; (void)c; return 0; }
static inline int regulator_bulk_disable(int n, struct regulator_bulk_data *c) { (void)n; (void)c; return 0; }
struct gpio_desc;
enum gpiod_flags { GPIOD_ASIS = 0, GPIOD_IN = 1, GPIOD_OUT_LOW = 3, GPIOD_OUT_HIGH = 7 };
static inline struct gpio_desc *devm_gpiod_get_optional(struct device *d, const char *id, enum gpiod_flags f) { (void)d; (void)id; (void)f; return NULL; }
static inline struct gpio_desc *devm_gpiod_get(struct device *d, const char *id, enum gpiod_flags f) { (void)d; (void)id; (void)f; return ERR_PTR(-ENOENT); }
static inline void gpiod_set_value(struct gpio_desc *g, int v) { (void)g; (void)v; }
static inline void gpiod_set_value_cansleep(struct gpio_desc *g, int v) { (void)g; (void)v; }
static inline int gpiod_get_value(const struct gpio_desc *g) { (void)g; return 0; }
static inline int gpiod_get_value_cansleep(const struct gpio_desc *g) { (void)g; return 0; }
static inline int gpiod_direction_output(struct gpio_desc *g, int v) { (void)g; (void)v; return 0; }
static inline int gpiod_direction_input(struct gpio_desc *g) { (void)g; return 0; }
/* no GPIO chip here, so no descriptor is valid: what v6.8 returns for one */
static inline int gpiod_to_irq(const struct gpio_desc *g) { (void)g; return -EINVAL; }
static inline int gpiod_set_consumer_name(struct gpio_desc *g, const char *name) { (void)g; (void)name; return 0; }
struct clk;
static inline struct clk *devm_clk_get_enabled(struct device *d, const char *id) { (void)d; (void)id; return ERR_PTR(-ENOENT); }
static inline struct clk *devm_clk_get_optional_enabled(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline unsigned long clk_get_rate(struct clk *c) { (void)c; return 0; }

typedef enum irqreturn { IRQ_NONE = 0, IRQ_HANDLED = 1, IRQ_WAKE_THREAD = 2 } irqreturn_t;
typedef irqreturn_t (*irq_handler_t)(int, void *);
#define IRQF_TRIGGER_NONE 0x00000000
#define IRQF_TRIGGER_RISING 0x00000001
#define IRQF_TRIGGER_FALLING 0x00000002
#define IRQF_TRIGGER_HIGH 0x00000004
#define IRQF_TRIGGER_LOW 0x00000008
#define IRQF_SHARED 0x00000080
#define IRQF_ONESHOT 0x00002000
#define IRQF_NO_AUTOEN 0x00080000
#define IRQ_TYPE_NONE 0
#define IRQ_TYPE_EDGE_RISING 1
#define IRQ_TYPE_EDGE_FALLING 2
#define IRQ_TYPE_LEVEL_HIGH 4
#define IRQ_TYPE_LEVEL_LOW 8
struct irq_data;
static inline struct irq_data *irq_get_irq_data(unsigned irq) { (void)irq; return NULL; }
static inline u32 irqd_get_trigger_type(struct irq_data *d) { (void)d; return 0; }
static inline u32 irq_get_trigger_type(unsigned int irq) { (void)irq; return 0; }
static inline int devm_request_threaded_irq(struct device *d, unsigned irq, irq_handler_t h, irq_handler_t t, unsigned long f, const char *n, void *id) { (void)d; (void)irq; (void)h; (void)t; (void)f; (void)n; (void)id; return -ENOSYS; }
static inline int devm_request_irq(struct device *d, unsigned irq, irq_handler_t h, unsigned long f, const char *n, void *id) { (void)d; (void)irq; (void)h; (void)f; (void)n; (void)id; return -ENOSYS; }
static inline int request_threaded_irq(unsigned irq, irq_handler_t h, irq_handler_t t, unsigned long f, const char *n, void *id) { (void)irq; (void)h; (void)t; (void)f; (void)n; (void)id; return -ENOSYS; }
static inline void free_irq(unsigned irq, void *id) { (void)irq; (void)id; }
static inline void disable_irq(unsigned irq) { (void)irq; }
static inline void enable_irq(unsigned irq) { (void)irq; }
static inline void disable_irq_nosync(unsigned irq) { (void)irq; }

/* ---- module ------------------------------------------------------------------------------ */
#define THIS_MODULE NULL
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_ALIAS(x)
#define MODULE_VERSION(x)
#define MODULE_SOFTDEP(x)
#define MODULE_DEVICE_TABLE(type, name)
#define MODULE_IMPORT_NS(ns)
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define EXPORT_SYMBOL_NS(x, ns)
#define EXPORT_SYMBOL_NS_GPL(x, ns)
#define module_param(n, t, p)
#define module_param_named(n, v, t, p)
#define module_param_array(n, t, nump, p)
#define MODULE_PARM_DESC(n, d)

/* ---- crc8 --------------------------------------------------------------------------- */
#define CRC8_TABLE_SIZE 256
#define DECLARE_CRC8_TABLE(t) static u8 t[CRC8_TABLE_SIZE]
#define CRC8_INIT_VALUE 0xFF
#define CRC8_GOOD_VALUE(t) (t[0xFF])
void crc8_populate_msb(u8 table[CRC8_TABLE_SIZE], u8 polynomial);
void crc8_populate_lsb(u8 table[CRC8_TABLE_SIZE], u8 polynomial);
u8 crc8(const u8 table[CRC8_TABLE_SIZE], const u8 *pdata, size_t nbytes, u8 crc);

/* ---- util_macros.h: find_closest ------------------------------------------------------- */
#define __find_closest(x, a, as, op) ({ \
    __typeof__(as) __fc_i, __fc_as = (as) - 1; \
    __typeof__(x) __fc_x = (x); \
    __typeof__(*a) const *__fc_a = (a); \
    for (__fc_i = 0; __fc_i < __fc_as; __fc_i++) { \
        if (__fc_x op DIV_ROUND_CLOSEST(__fc_a[__fc_i] + __fc_a[__fc_i + 1], 2)) break; } \
    (__fc_i); })
#define find_closest(x, a, as) __find_closest(x, a, as, <=)
#define find_closest_descending(x, a, as) __find_closest(x, a, as, >=)

/* ---- sysfs attributes (served as files by shim/src/serve.c) --------------------------- */
struct attribute { const char *name; umode_t mode; };
struct attribute_group {
    const char *name;
    umode_t (*is_visible)(struct kobject *, struct attribute *, int);
    struct attribute **attrs;
};
struct device_attribute {
    struct attribute attr;
    ssize_t (*show)(struct device *dev, struct device_attribute *attr, char *buf);
    ssize_t (*store)(struct device *dev, struct device_attribute *attr, const char *buf, size_t count);
};
#define S_IRUGO 0444
#define S_IWUGO 0222
#define S_IRWXUGO (S_IRWXU | S_IRWXG | S_IRWXO)
#define S_IALLUGO (S_ISUID | S_ISGID | S_ISVTX | S_IRWXUGO)
#define __ATTR(_name, _mode, _show, _store) { .attr = { .name = #_name, .mode = (_mode) }, .show = _show, .store = _store }
#define __ATTR_RO(_name) { .attr = { .name = #_name, .mode = 0444 }, .show = _name##_show }
#define __ATTR_RO_MODE(_name, _mode) { .attr = { .name = #_name, .mode = (_mode) }, .show = _name##_show }
#define __ATTR_WO(_name) { .attr = { .name = #_name, .mode = 0200 }, .store = _name##_store }
#define __ATTR_RW(_name) __ATTR(_name, 0644, _name##_show, _name##_store)
#define __ATTR_RW_MODE(_name, _mode) __ATTR(_name, _mode, _name##_show, _name##_store)
#define __ATTR_NULL { .attr = { .name = NULL } }
#define DEVICE_ATTR(_name, _mode, _show, _store) struct device_attribute dev_attr_##_name = __ATTR(_name, _mode, _show, _store)
#define DEVICE_ATTR_RO(_name) struct device_attribute dev_attr_##_name = __ATTR_RO(_name)
#define DEVICE_ATTR_WO(_name) struct device_attribute dev_attr_##_name = __ATTR_WO(_name)
#define DEVICE_ATTR_RW(_name) struct device_attribute dev_attr_##_name = __ATTR_RW(_name)
#define ATTRIBUTE_GROUPS(_name) \
    static const struct attribute_group _name##_group = { .attrs = _name##_attrs }; \
    static const struct attribute_group *_name##_groups[] = { &_name##_group, NULL }
#define __ATTRIBUTE_GROUPS(_name) static const struct attribute_group *_name##_groups[] = { &_name##_group, NULL }
static inline struct device *kobj_to_dev(struct kobject *k) { return (struct device *)(void *)k; }
enum kobject_action { KOBJ_ADD, KOBJ_REMOVE, KOBJ_CHANGE, KOBJ_MOVE, KOBJ_ONLINE, KOBJ_OFFLINE, KOBJ_BIND, KOBJ_UNBIND };
static inline int kobject_uevent(struct kobject *k, enum kobject_action a) { (void)k; (void)a; return 0; }
static inline void sysfs_notify(struct kobject *k, const char *dir, const char *attr) { (void)k; (void)dir; (void)attr; }
/* device_create_file(): a file in the device's own sysfs directory */
int device_create_file(struct device *dev, const struct device_attribute *attr);
static inline void device_remove_file(struct device *dev, const struct device_attribute *attr) { (void)dev; (void)attr; }

/* Publish one attribute of dev as <dir>/<name>: read() calls show, write() calls store.
 * The name is the attribute's own unless name is given. */
int ferry_publish(struct device *dev, const char *dir, const char *name, struct device_attribute *attr, umode_t mode);
/* The smallest N with no <dir>/<prefix>N served yet (iio:deviceN, hwmonN), or -errno.
 * ponytail: two drivers probing at the same instant can pick the same N; SLM starts them in turn. */
#define FERRY_MAX_ID 256
int ferry_free_id(const char *dir, const char *prefix);
/* Publish every visible attribute of a group list (the sysfs_create_groups() rules). */
int ferry_publish_groups(struct device *dev, const char *dir, const struct attribute_group **groups);
/* sysfs_create_group(): one group, by the same rules; -EINVAL before the device has a directory,
 * as Linux returns for a kobject with no sysfs node. Removal is a no-op, like device_remove_file(). */
static inline int sysfs_create_group(struct kobject *kobj, const struct attribute_group *grp)
{
    const struct attribute_group *groups[] = { grp, NULL };
    struct device *dev = kobj_to_dev(kobj);

    if (!dev->ferry_dir)
        return -EINVAL;
    return ferry_publish_groups(dev, dev->ferry_dir, groups);
}
static inline void sysfs_remove_group(struct kobject *kobj, const struct attribute_group *grp) { (void)kobj; (void)grp; }
int sysfs_chmod_file(struct kobject *kobj, const struct attribute *attr, umode_t mode);
struct i2c_client;
void ferry_unpublish_except(struct device *keep);
int ferry_i2c_publish_client(struct i2c_client *client, const char *dir);

/* ---- I2C ------------------------------------------------------------------------------- */
#include <uapi/linux/i2c.h>
#define I2C_NAME_SIZE 20
#define I2C_CLIENT_PEC 0x04
#define I2C_CLIENT_TEN 0x10
#define I2C_CLIENT_SCCB 0x9000
#define I2C_CLASS_HWMON (1 << 0)
#define I2C_CLASS_SPD (1 << 7)
#define I2C_CLIENT_END 0xfffeU
#define I2C_ADDRS(addr, addrs...) ((const unsigned short []){ addr, ## addrs, I2C_CLIENT_END })
#define I2C_SMBUS_BLOCK_MAX 32
struct i2c_device_id { char name[I2C_NAME_SIZE]; kernel_ulong_t driver_data; };
struct i2c_adapter {
    int nr;                         /* the number Linux gave the bus: part of dev_name() */
    int fd;                         /* the QNX bus, /dev/i2cN */
    char name[48];
    struct device dev;
};
struct i2c_client {
    unsigned short flags;
    unsigned short addr;
    char name[I2C_NAME_SIZE];
    struct i2c_adapter *adapter;
    struct device dev;
    int init_irq;
    int irq;
};
struct i2c_board_info { char type[I2C_NAME_SIZE]; unsigned short flags; unsigned short addr; int irq; };
enum i2c_alert_protocol { I2C_PROTOCOL_SMBUS_ALERT, I2C_PROTOCOL_SMBUS_HOST_NOTIFY };

/* i2c_lock_bus(): the one bus mutex i2c_transfer() takes (recursive, so a holder may transfer) */
extern struct mutex ferry_i2c_bus;
#define I2C_LOCK_ROOT_ADAPTER 0x01
#define I2C_LOCK_SEGMENT 0x02
static inline void i2c_lock_bus(struct i2c_adapter *a, unsigned int f) { (void)a; (void)f; mutex_lock(&ferry_i2c_bus); }
static inline void i2c_unlock_bus(struct i2c_adapter *a, unsigned int f) { (void)a; (void)f; mutex_unlock(&ferry_i2c_bus); }
static inline int i2c_adapter_id(struct i2c_adapter *a) { return a->nr; }

struct i2c_driver {
    unsigned int class;
    int (*probe)(struct i2c_client *client);
    void (*remove)(struct i2c_client *client);
    void (*shutdown)(struct i2c_client *client);
    void (*alert)(struct i2c_client *client, enum i2c_alert_protocol type, unsigned int data);
    int (*detect)(struct i2c_client *client, struct i2c_board_info *info);
    const unsigned short *address_list;
    struct device_driver driver;
    const struct i2c_device_id *id_table;
    u32 flags;
};
#define to_i2c_client(d) container_of(d, struct i2c_client, dev)
#define I2C_MODULE_PREFIX "i2c:"
#define to_i2c_driver(d) container_of(d, struct i2c_driver, driver)
static inline void *i2c_get_clientdata(const struct i2c_client *c) { return dev_get_drvdata(&c->dev); }
static inline void i2c_set_clientdata(struct i2c_client *c, void *data) { dev_set_drvdata(&c->dev, data); }
static inline struct i2c_adapter *i2c_verify_adapter(struct device *d) { (void)d; return NULL; }
u32 i2c_get_functionality(struct i2c_adapter *adap);
static inline int i2c_check_functionality(struct i2c_adapter *adap, u32 func) { return (func & i2c_get_functionality(adap)) == func; }
const struct i2c_device_id *i2c_match_id(const struct i2c_device_id *id, const struct i2c_client *client);
const struct of_device_id *i2c_of_match_device(const struct of_device_id *matches, struct i2c_client *client);
const struct i2c_device_id *i2c_client_get_device_id(const struct i2c_client *client);
const void *i2c_get_match_data(const struct i2c_client *client);
int i2c_transfer(struct i2c_adapter *adap, struct i2c_msg *msgs, int num);
int i2c_master_send(const struct i2c_client *client, const char *buf, int count);
int i2c_master_recv(const struct i2c_client *client, char *buf, int count);
#define i2c_master_send_dmasafe i2c_master_send
#define i2c_master_recv_dmasafe i2c_master_recv
s32 i2c_smbus_xfer(struct i2c_adapter *adapter, u16 addr, unsigned short flags, char read_write,
                   u8 command, int protocol, union i2c_smbus_data *data);
s32 i2c_smbus_read_byte(const struct i2c_client *client);
s32 i2c_smbus_write_byte(const struct i2c_client *client, u8 value);
s32 i2c_smbus_read_byte_data(const struct i2c_client *client, u8 command);
s32 i2c_smbus_write_byte_data(const struct i2c_client *client, u8 command, u8 value);
s32 i2c_smbus_read_word_data(const struct i2c_client *client, u8 command);
s32 i2c_smbus_write_word_data(const struct i2c_client *client, u8 command, u16 value);
s32 i2c_smbus_read_block_data(const struct i2c_client *client, u8 command, u8 *values);
s32 i2c_smbus_write_block_data(const struct i2c_client *client, u8 command, u8 length, const u8 *values);
s32 i2c_smbus_read_i2c_block_data(const struct i2c_client *client, u8 command, u8 length, u8 *values);
s32 i2c_smbus_write_i2c_block_data(const struct i2c_client *client, u8 command, u8 length, const u8 *values);
s32 i2c_smbus_read_i2c_block_data_or_emulated(const struct i2c_client *client, u8 command, u8 length, u8 *values);
static inline s32 i2c_smbus_read_word_swapped(const struct i2c_client *client, u8 command)
{
    s32 value = i2c_smbus_read_word_data(client, command);
    return (value < 0) ? value : swab16((u16)value);
}
static inline s32 i2c_smbus_write_word_swapped(const struct i2c_client *client, u8 command, u16 value)
{
    return i2c_smbus_write_word_data(client, command, swab16(value));
}
/* a second address of the same chip, on the same bus (i2c_new_dummy_device()) */
struct i2c_client *i2c_new_dummy_device(struct i2c_adapter *adapter, u16 address);
struct i2c_client *devm_i2c_new_dummy_device(struct device *dev, struct i2c_adapter *adapter, u16 address);
static inline void i2c_unregister_device(struct i2c_client *client) { (void)client; }
/* The driver the process carries: module_i2c_driver() names it. */
extern struct i2c_driver *ferry_i2c_driver;
#define module_i2c_driver(drv) struct i2c_driver *ferry_i2c_driver = &(drv)
#define module_driver(drv, reg, unreg, ...) struct i2c_driver *ferry_i2c_driver = &(drv)
#define builtin_i2c_driver(drv) module_i2c_driver(drv)
/* A driver with its own module_init() registers here; main.c holds a weak definition for it. */
#define i2c_add_driver(drv) (ferry_i2c_driver = (drv), 0)
#define i2c_del_driver(drv) do { } while (0)
/* a library's init (the PMBus core's) runs when the program starts, as a module's runs at load,
 * before any probe */
#ifdef FERRY_SELFTEST
/* one of Linux's lib self-tests (lib/test-kstrtox.c), built as its own program: its init is the
 * program, and it reports a failure with WARN, as it does in dmesg (tools/kunit.py counts them) */
#define module_init(fn) int main(void) { (void)fn(); return 0; }
#else
#define module_init(fn) static void __attribute__((constructor)) ferry_module_init_##fn(void) { (void)fn(); }
#endif
#define module_exit(fn) static void (*ferry_module_exit_##fn)(void) __attribute__((unused)) = fn

#endif
