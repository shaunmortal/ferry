/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The few KUnit calls Linux's own unit tests for the IIO core use (drivers/iio/test), so that
 * those tests, unmodified, build against the shim into one QNX program: kunit_test_suite()
 * gives it a main() that runs each case and prints KTAP, as KUnit does.
 * ponytail: no kunit_kmalloc bookkeeping (the program exits after the suite), no parameterised
 * cases; add them when a test needs them.
 */
#ifndef FERRY_KUNIT_TEST_H
#define FERRY_KUNIT_TEST_H

#include <stdio.h>
#include <string.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/err.h>

struct kunit {
	int failures;
};

struct kunit_case {
	void (*run_case)(struct kunit *test);
	const char *name;
};

struct kunit_suite {
	const char *name;
	struct kunit_case *test_cases;
};

#define KUNIT_CASE(fn) { .run_case = fn, .name = #fn }

static inline void *kunit_kmalloc(struct kunit *test, size_t size, gfp_t gfp)
{
	(void)test;
	return kmalloc(size, gfp);
}

#define KUNIT_FAIL_AT(test, fmt, ...) do { \
		(test)->failures++; \
		printf("    # %s:%d: " fmt "\n", __FILE__, __LINE__, ##__VA_ARGS__); \
	} while (0)

#define KUNIT_EXPECT_EQ(test, left, right) do { \
		long long l_ = (long long)(left), r_ = (long long)(right); \
		if (l_ != r_) \
			KUNIT_FAIL_AT(test, "Expected %s == %s, but %lld != %lld", #left, #right, l_, r_); \
	} while (0)

#define KUNIT_EXPECT_STREQ(test, left, right) do { \
		const char *l_ = (left), *r_ = (right); \
		if (strcmp(l_, r_)) \
			KUNIT_FAIL_AT(test, "Expected %s == %s, but \"%s\" != \"%s\"", #left, #right, l_, r_); \
	} while (0)

/* an ASSERT ends the case, as KUnit's does */
#define KUNIT_ASSERT_NOT_ERR_OR_NULL(test, ptr) do { \
		if (IS_ERR_OR_NULL(ptr)) { \
			KUNIT_FAIL_AT(test, "%s is NULL or an error", #ptr); \
			return; \
		} \
	} while (0)

static inline int kunit_run_suite(const struct kunit_suite *suite)
{
	int n = 0, failed = 0, i;

	while (suite->test_cases[n].run_case)
		n++;
	printf("KTAP version 1\n1..1\n    KTAP version 1\n    # Subtest: %s\n    1..%d\n", suite->name, n);
	for (i = 0; i < n; i++) {
		struct kunit test = { 0 };

		suite->test_cases[i].run_case(&test);
		failed += !!test.failures;
		printf("    %s %d %s\n", test.failures ? "not ok" : "ok", i + 1, suite->test_cases[i].name);
	}
	printf("# %s: pass:%d fail:%d skip:0 total:%d\n%s 1 %s\n",
	       suite->name, n - failed, failed, n, failed ? "not ok" : "ok", suite->name);
	return failed ? 1 : 0;
}

#define kunit_test_suite(suite) int main(void) { return kunit_run_suite(&(suite)); }

#endif
