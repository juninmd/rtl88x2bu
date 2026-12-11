/*
 * Original byte-at-a-time Michael MIC implementation, kept as the reference
 * oracle for the host tests and as the performance baseline. It intentionally
 * mirrors the pre-optimization core/rtw_security.c code.
 */
#ifndef __TEST_MIC_REFERENCE_H_
#define __TEST_MIC_REFERENCE_H_

#include <string.h>

static inline u32 ref_get32(const u8 *p)
{
	u32 v = 0;
	int i;

	for (i = 0; i < 4; i++)
		v |= ((u32)p[i]) << (8 * i);
	return v;
}

static inline void ref_put32(u8 *p, u32 v)
{
	int i;

	for (i = 0; i < 4; i++) {
		p[i] = (u8)(v & 0xff);
		v >>= 8;
	}
}

static inline void ref_clear(struct mic_data *m)
{
	m->L = m->K0;
	m->R = m->K1;
	m->nBytesInM = 0;
	m->M = 0;
}

static inline void ref_setkey(struct mic_data *m, const u8 *key)
{
	m->K0 = ref_get32(key);
	m->K1 = ref_get32(key + 4);
	ref_clear(m);
}

static inline void ref_appendbyte(struct mic_data *m, u8 b)
{
	m->M |= ((unsigned long)b) << (8 * m->nBytesInM);
	m->nBytesInM++;
	if (m->nBytesInM >= 4) {
		m->L ^= m->M;
		m->R ^= ROL32(m->L, 17);
		m->L += m->R;
		m->R ^= ((m->L & 0xff00ff00) >> 8) | ((m->L & 0x00ff00ff) << 8);
		m->L += m->R;
		m->R ^= ROL32(m->L, 3);
		m->L += m->R;
		m->R ^= ROR32(m->L, 2);
		m->L += m->R;
		m->M = 0;
		m->nBytesInM = 0;
	}
}

static inline void ref_append(struct mic_data *m, const u8 *src, u32 n)
{
	while (n > 0) {
		ref_appendbyte(m, *src++);
		n--;
	}
}

static inline void ref_getmic(struct mic_data *m, u8 *dst)
{
	ref_appendbyte(m, 0x5a);
	ref_appendbyte(m, 0);
	ref_appendbyte(m, 0);
	ref_appendbyte(m, 0);
	ref_appendbyte(m, 0);
	while (m->nBytesInM != 0)
		ref_appendbyte(m, 0);
	ref_put32(dst, m->L);
	ref_put32(dst + 4, m->R);
	ref_clear(m);
}

static inline void ref_calctkipmic(const u8 *key, const u8 *hdr, const u8 *data,
				   u32 data_len, u8 *mic, u8 pri)
{
	struct mic_data m;
	u8 priority[4] = {0, 0, 0, 0};

	ref_setkey(&m, key);
	priority[0] = pri;
	if (hdr[1] & 1) {
		ref_append(&m, &hdr[16], 6);
		ref_append(&m, &hdr[(hdr[1] & 2) ? 24 : 10], 6);
	} else {
		ref_append(&m, &hdr[4], 6);
		ref_append(&m, &hdr[(hdr[1] & 2) ? 16 : 10], 6);
	}
	ref_append(&m, priority, 4);
	ref_append(&m, data, data_len);
	ref_getmic(&m, mic);
}

#endif /* __TEST_MIC_REFERENCE_H_ */
