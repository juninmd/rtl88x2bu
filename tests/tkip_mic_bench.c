/*
 * Host-side microbenchmark: batched Michael MIC append (new) versus the
 * original byte-at-a-time append on the same payload sizes.
 *
 * Build and run with tests/run_tests.sh. Numbers are indicative only; the
 * absolute throughput differs on the target CPU, the ratio does not depend
 * on kernel/hardware registers because the MIC is pure CPU work.
 */
#include <drv_types.h>
#include <rtw_mic.h>
#include "mic_reference.h"

#include <stdio.h>
#include <time.h>

#define TRIALS 5

static volatile u32 sink;

/* Keep the reference on the same ABI/aliasing footing as the driver function. */
static __attribute__((noinline)) void old_append(struct mic_data *m,
						 const u8 *src, u32 n)
{
	ref_append(m, src, n);
}

static double now_sec(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static double run_once(int reference, const u8 *key, const u8 *buf, u32 len,
		       u32 iters)
{
	struct mic_data m;
	double start;
	u32 i;

	if (reference)
		ref_setkey(&m, key);
	else
		rtw_secmicsetkey(&m, (u8 *)key);

	start = now_sec();
	for (i = 0; i < iters; i++) {
		if (reference)
			old_append(&m, buf, len);
		else
			rtw_secmicappend(&m, (u8 *)buf, len);
	}
	start = now_sec() - start;
	sink ^= m.L ^ m.R;
	return start;
}

static double median(double *v, int n)
{
	int i, j;
	double t;

	for (i = 1; i < n; i++) {
		t = v[i];
		for (j = i - 1; j >= 0 && v[j] > t; j--)
			v[j + 1] = v[j];
		v[j + 1] = t;
	}
	return v[n / 2];
}

int main(void)
{
	static const u32 sizes[] = {64, 256, 512, 1500, 9000};
	u8 key[8] = {0, 1, 2, 3, 4, 5, 6, 7};
	u8 buf[9000];
	double old_t[TRIALS], new_t[TRIALS];
	double old_s, new_s, old_mbps, new_mbps;
	u32 i, t, len, iters;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = (u8)(i * 31 + 7);

	printf("%8s %14s %14s %10s\n", "bytes", "old MB/s", "new MB/s", "speedup");
	for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		len = sizes[i];
		iters = (24u * 1024u * 1024u) / len;
		if (iters < 1000)
			iters = 1000;

		/* Warm up both paths. */
		run_once(1, key, buf, len, iters / 10 + 1);
		run_once(0, key, buf, len, iters / 10 + 1);

		for (t = 0; t < TRIALS; t++) {
			/* Alternate to spread frequency/steal noise. */
			old_t[t] = run_once(1, key, buf, len, iters);
			new_t[t] = run_once(0, key, buf, len, iters);
		}

		old_s = median(old_t, TRIALS);
		new_s = median(new_t, TRIALS);
		old_mbps = ((double)len * iters) / old_s / (1024.0 * 1024.0);
		new_mbps = ((double)len * iters) / new_s / (1024.0 * 1024.0);
		printf("%8u %14.1f %14.1f %9.2fx\n", len, old_mbps, new_mbps,
		       new_mbps / old_mbps);
	}

	return sink == 0xdeadbeef ? 1 : 0;
}
