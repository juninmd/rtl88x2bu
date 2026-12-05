/******************************************************************************
 * Test common header - provides stubs for kernel functions used in tests
 * This allows the optimized code to be compiled and tested in userspace
 *****************************************************************************/

#ifndef _TEST_COMMON_H_
#define _TEST_COMMON_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include <time.h>

/* Type definitions matching kernel */
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef unsigned long systime;
typedef void *PVOID;
typedef int sint;
typedef uint32_t uint;
typedef int bool;

#ifndef NULL
#define NULL ((void *)0)
#endif

#ifndef TRUE
#define TRUE 1
#endif

#ifndef FALSE
#define FALSE 0
#endif

#ifndef _SUCCESS
#define _SUCCESS 0
#endif

#ifndef _FAIL
#define _FAIL (-1)
#endif

#define ETH_ALEN 6
#define ETH_HLEN 14
#define MAX_NETWORK_ADDR_LEN 17

#define NAT25_IPV4 01
#define NAT25_IPV6 02
#define NAT25_IPX 03
#define NAT25_APPLE 04
#define NAT25_PPPOE 05

#define NAT25_HASH_BITS 4
#define NAT25_HASH_SIZE (1 << NAT25_HASH_BITS)
#define NAT25_AGEING_TIME 300

#define RTL_RELAY_TAG_LEN ETH_ALEN
#define TAG_HDR_LEN 4
#define MAGIC_CODE 0x8186
#define MAGIC_CODE_LEN 2
#define WAIT_TIME_PPPOE 5

#define HZ 1000
#define jiffies (test_jiffies)
static unsigned long test_jiffies = 0;

/* Time comparison macros */
#define time_after(a,b) ((long)(b) - (long)(a) < 0)
#define time_before(a,b) time_after(b,a)
#define time_before_eq(a,b) (!time_after(a,b))
#define time_after_eq(a,b) (!time_before(a,b))

/* Memory operations */
#define _rtw_memset memset
#define _rtw_memcpy memcpy
#define _rtw_malloc malloc
#define _rtw_mfree free

/* List operations (simplified) */
struct _rtw_listhead {
    struct _rtw_listhead *next, *prev;
};
typedef struct _rtw_listhead _rtw_listhead;

static inline void _rtw_init_listhead(_rtw_listhead *list) {
    list->next = list->prev = list;
}

/* CPU endianness */
#define cpu_to_le32(x) (x)
#define le32_to_cpu(x) (x)

/* Byte order */
#define ntohs(x) (x)
#define htons(x) (x)

/* Bit operations */
#define BIT(x) (1U << (x))

/* Debug macros */
#define RTW_INFO(fmt, ...) printf(fmt, ##__VA_ARGS__)
#define RTW_PRINT(fmt, ...) printf(fmt, ##__VA_ARGS__)
#define RTW_DBG(fmt, ...) printf(fmt, ##__VA_ARGS__)

/* Min/Max */
#define MIN(a,b) ((a) < (b) ? (a) : (b))
#define MAX(a,b) ((a) > (b) ? (a) : (b))

/* Alignment */
#define RND4(x) (((x) + 3) & ~3)
#define SIZE_PTR unsigned long

/* ROL/ROR */
#define ROL32(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

/* Test utilities */
#define TEST_ASSERT(cond, msg) \
    do { \
        if (!(cond)) { \
            printf("FAIL: %s:%d - %s\n", __FILE__, __LINE__, msg); \
            exit(1); \
        } else { \
            printf("PASS: %s\n", msg); \
        } \
    } while(0)

#define TEST_ASSERT_EQ(a, b, msg) \
    do { \
        if ((a) != (b)) { \
            printf("FAIL: %s:%d - %s (expected %d, got %d)\n", __FILE__, __LINE__, msg, (int)(b), (int)(a)); \
            exit(1); \
        } else { \
            printf("PASS: %s\n", msg); \
        } \
    } while(0)

#define TEST_ASSERT_MEM_EQ(a, b, len, msg) \
    do { \
        if (memcmp((a), (b), (len)) != 0) { \
            printf("FAIL: %s:%d - %s\n", __FILE__, __LINE__, msg); \
            printf("  Expected: "); \
            for (size_t i = 0; i < (len); i++) printf("%02x ", ((u8*)(b))[i]); \
            printf("\n  Got:      "); \
            for (size_t i = 0; i < (len); i++) printf("%02x ", ((u8*)(a))[i]); \
            printf("\n"); \
            exit(1); \
        } else { \
            printf("PASS: %s\n", msg); \
        } \
    } while(0)

/* Forward declarations for test timing */
static inline void test_advance_jiffies(unsigned long delta) {
    test_jiffies += delta;
}

/* PPPoE structures (minimal) */
struct pppoe_hdr {
    u8 vertype;
    u8 code;
    u16 session_id;
    u16 length;
    u8 tag[0];
};

struct pppoe_tag {
    u16 tag_type;
    u16 tag_len;
    u8 tag_data[0];
};

#endif /* _TEST_COMMON_H_ */
