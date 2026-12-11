/*
 * Host-side correctness tests for the Michael MIC (TKIP) implementation.
 *
 * The optimized driver code in core/rtw_mic.c is compared against an
 * independent copy of the original byte-at-a-time reference implementation
 * and against fixed vectors produced by a separate Python model.
 */
#include <drv_types.h>
#include <rtw_mic.h>
#include "mic_reference.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		failures++; \
	} \
} while (0)

/* -------------------------------------------------------------- test helpers */

static u32 rng_state = 0x12345678;

static u32 rng_next(void)
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 17;
	rng_state ^= rng_state << 5;
	return rng_state;
}

static void fill(u8 *buf, u32 len)
{
	u32 i;

	for (i = 0; i < len; i++)
		buf[i] = (u8)rng_next();
}

static void mic_of(struct mic_data *m, const u8 *key, const u8 *data, u32 len,
		   u8 out[8])
{
	rtw_secmicsetkey(m, (u8 *)key);
	rtw_secmicappend(m, (u8 *)data, len);
	rtw_secgetmic(m, out);
}

/* -------------------------------------------------------------------- tests */

static void test_reference_vectors(void)
{
	static const u8 key[8] = {0, 1, 2, 3, 4, 5, 6, 7};
	static const u8 data10[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
	static const u8 exp_empty[8] = {0xf7, 0x2f, 0x78, 0xd0, 0xcb, 0x87, 0x8e, 0xdb};
	static const u8 exp_abc[8] = {0xb4, 0x42, 0x23, 0x80, 0xf6, 0x01, 0x58, 0x62};
	static const u8 exp_10[8] = {0x1c, 0x95, 0x1d, 0xd4, 0xd3, 0xa4, 0x7a, 0x08};
	u8 out[8];
	struct mic_data m;

	mic_of(&m, key, (const u8 *)"", 0, out);
	CHECK(memcmp(out, exp_empty, 8) == 0);
	mic_of(&m, key, (const u8 *)"abc", 3, out);
	CHECK(memcmp(out, exp_abc, 8) == 0);
	mic_of(&m, key, data10, sizeof(data10), out);
	CHECK(memcmp(out, exp_10, 8) == 0);
}

static void test_lengths_and_prefixes(void)
{
	u8 data[600], a[8], b[8], prefix;
	struct mic_data ma, mb;
	u32 len;

	fill(data, sizeof(data));
	for (len = 0; len <= sizeof(data); len++) {
		for (prefix = 0; prefix < 4; prefix++) {
			rtw_secmicsetkey(&ma, data);
			ref_setkey(&mb, data);
			rtw_secmicappend(&ma, data, prefix);
			ref_append(&mb, data, prefix);
			rtw_secmicappend(&ma, data + prefix, len);
			ref_append(&mb, data + prefix, len);
			rtw_secgetmic(&ma, a);
			ref_getmic(&mb, b);
			CHECK(memcmp(a, b, 8) == 0);
		}
	}
}

static void test_chunked_appends(void)
{
	u8 data[1024], a[8], b[8];
	struct mic_data ma, mb;
	u32 off, step, len = sizeof(data);

	fill(data, len);
	rtw_secmicsetkey(&ma, data);
	ref_setkey(&mb, data);
	for (off = 0; off < len; off += step) {
		step = 1 + (rng_next() % 23);
		if (off + step > len)
			step = len - off;
		rtw_secmicappend(&ma, data + off, step);
		ref_append(&mb, data + off, step);
	}
	rtw_secgetmic(&ma, a);
	ref_getmic(&mb, b);
	CHECK(memcmp(a, b, 8) == 0);
}

static void test_byte_at_a_time(void)
{
	u8 data[257], a[8], b[8];
	struct mic_data ma, mb;
	u32 i;

	fill(data, sizeof(data));
	rtw_secmicsetkey(&ma, data);
	ref_setkey(&mb, data);
	for (i = 0; i < sizeof(data); i++)
		rtw_secmicappendbyte(&ma, data[i]);
	ref_append(&mb, data, sizeof(data));
	rtw_secgetmic(&ma, a);
	ref_getmic(&mb, b);
	CHECK(memcmp(a, b, 8) == 0);
}

static void test_getmic_resets_state(void)
{
	u8 data[32], first[8], second[8];
	struct mic_data m;

	fill(data, sizeof(data));
	mic_of(&m, data, data, sizeof(data), first);
	mic_of(&m, data, data, sizeof(data), second);
	CHECK(memcmp(first, second, 8) == 0);
	CHECK(m.nBytesInM == 0 && m.M == 0);
}

static void test_tkip_pipeline(void)
{
	u8 key[16], hdr[32], data[128], a[8], b[8];
	u32 len, combo;

	fill(key, sizeof(key));
	fill(data, sizeof(data));
	for (combo = 0; combo < 4; combo++) {
		for (len = 0; len <= sizeof(data); len += 17) {
			fill(hdr, sizeof(hdr));
			hdr[1] = (u8)combo;
			rtw_seccalctkipmic(key, hdr, data, len, a, (u8)len);
			ref_calctkipmic(key, hdr, data, len, b, (u8)len);
			CHECK(memcmp(a, b, 8) == 0);
		}
	}
}

int main(void)
{
	test_reference_vectors();
	test_lengths_and_prefixes();
	test_chunked_appends();
	test_byte_at_a_time();
	test_getmic_resets_state();
	test_tkip_pipeline();

	if (failures) {
		fprintf(stderr, "tkip_mic: %d check(s) failed\n", failures);
		return 1;
	}
	printf("tkip_mic: all checks passed\n");
	return 0;
}
