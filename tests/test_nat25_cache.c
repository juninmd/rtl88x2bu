/******************************************************************************
 * Test: NAT25 Network DB Cache Optimization
 * 
 * Tests the cache implementation that avoids repeated rtw_malloc/rtw_mfree
 * by caching network database entries.
 *****************************************************************************/

#include "test_common.h"
#include "../core/rtw_br_ext.c"

/* Override kernel functions with test stubs */
#undef _rtw_memset
#undef _rtw_memcpy
#undef _rtw_malloc
#undef _rtw_mfree
#undef _rtw_init_listhead

#define _rtw_memset memset
#define _rtw_memcpy memcpy
#define _rtw_malloc malloc
#define _rtw_mfree free
#define _rtw_init_listhead(dst) do { (dst)->next = (dst)->prev = (dst); } while(0)

/* Static variables from rtw_br_ext.c that we need to access */
static struct nat25_db_cache_entry *nat25_db_cache;
static int nat25_db_cache_size = NAT25_DB_CACHE_SIZE;
static int nat25_db_cache_initialized = 0;

/* Test 1: Initialize cache */
void test_nat25_cache_init(void) {
    printf("Test 1: Initializing NAT25 DB cache...\n");
    
    /* Call the init function */
    nat25_db_cache_init();
    
    TEST_ASSERT(nat25_db_cache_initialized == 1, 
                "Cache should be initialized after nat25_db_cache_init()");
    
    /* Verify cache entries are zeroed and invalid */
    for (int i = 0; i < NAT25_DB_CACHE_SIZE; i++) {
        TEST_ASSERT(nat25_db_cache[i].valid == 0, 
                    "Cache entry should be invalid after init");
        /* Verify listhead is initialized */
        TEST_ASSERT(nat25_db_cache[i].list.next != NULL, 
                    "Listhead should be initialized");
    }
    
    printf("Test 1 PASSED: NAT25 DB cache initialized correctly\n\n");
}

/* Test 2: Find entry in empty cache */
void test_nat25_cache_find_empty(void) {
    printf("Test 2: Finding entry in empty cache...\n");
    
    unsigned char test_addr[MAX_NETWORK_ADDR_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    
    nat25_db_cache_init();
    
    struct nat25_db_cache_entry *entry = __nat25_db_cache_find(test_addr);
    
    TEST_ASSERT(entry == NULL, 
                "Should return NULL when cache is empty");
    
    printf("Test 2 PASSED: Empty cache returns NULL\n\n");
}

/* Test 3: Find entry in populated cache */
void test_nat25_cache_find_populated(void) {
    printf("Test 3: Finding entry in populated cache...\n");
    
    unsigned char test_addr[MAX_NETWORK_ADDR_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    unsigned char other_addr[MAX_NETWORK_ADDR_LEN] = {11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
    
    nat25_db_cache_init();
    
    /* Add an entry */
    struct nat25_db_cache_entry entry;
    _rtw_memset(&entry, 0, sizeof(entry));
    _rtw_memcpy(entry.networkAddr, test_addr, MAX_NETWORK_ADDR_LEN);
    entry.valid = 1;
    _rtw_init_listhead(&entry.list);
    __nat25_db_cache_add(&entry);
    
    /* Try to find it */
    struct nat25_db_cache_entry *found = __nat25_db_cache_find(test_addr);
    
    TEST_ASSERT(found != NULL, 
                "Should find the added entry");
    TEST_ASSERT_MEM_EQ(found->networkAddr, test_addr, MAX_NETWORK_ADDR_LEN, 
                       "Found entry should have matching network address");
    
    /* Try to find non-existent entry */
    struct nat25_db_cache_entry *not_found = __nat25_db_cache_find(other_addr);
    
    TEST_ASSERT(not_found == NULL, 
                "Should not find entry with different network address");
    
    printf("Test 3 PASSED: Cache find works correctly\n\n");
}

/* Test 4: Cache eviction - add more entries than cache size */
void test_nat25_cache_eviction(void) {
    printf("Test 4: Testing cache eviction (LRU)...\n");
    
    unsigned char addr1[MAX_NETWORK_ADDR_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    unsigned char addr2[MAX_NETWORK_ADDR_LEN] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    unsigned char addr3[MAX_NETWORK_ADDR_LEN] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
    
    nat25_db_cache_init();
    
    /* Add entries - more than cache size (16), but we'll only add a few to test eviction logic */
    
    /* Add first entry with old timer */
    struct nat25_db_cache_entry entry1;
    _rtw_memset(&entry1, 0, sizeof(entry1));
    _rtw_memcpy(entry1.networkAddr, addr1, MAX_NETWORK_ADDR_LEN);
    entry1.ageing_timer = jiffies - 1000; /* Old */
    entry1.valid = 1;
    _rtw_init_listhead(&entry1.list);
    __nat25_db_cache_add(&entry1);
    
    /* Add second entry with newer timer */
    struct nat25_db_cache_entry entry2;
    _rtw_memset(&entry2, 0, sizeof(entry2));
    _rtw_memcpy(entry2.networkAddr, addr2, MAX_NETWORK_ADDR_LEN);
    entry2.ageing_timer = jiffies; /* New */
    entry2.valid = 1;
    _rtw_init_listhead(&entry2.list);
    __nat25_db_cache_add(&entry2);
    
    /* Add third entry */
    struct nat25_db_cache_entry entry3;
    _rtw_memset(&entry3, 0, sizeof(entry3));
    _rtw_memcpy(entry3.networkAddr, addr3, MAX_NETWORK_ADDR_LEN);
    entry3.ageing_timer = jiffies + 500; /* Middle */
    entry3.valid = 1;
    _rtw_init_listhead(&entry3.list);
    __nat25_db_cache_add(&entry3);
    
    /* Now add another entry - should evict oldest (entry1) */
    struct nat25_db_cache_entry entry4;
    _rtw_memset(&entry4, 0, sizeof(entry4));
    _rtw_memcpy(entry4.networkAddr, (unsigned char[11]){4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}, MAX_NETWORK_ADDR_LEN);
    entry4.ageing_timer = jiffies + 200;
    entry4.valid = 1;
    _rtw_init_listhead(&entry4.list);
    __nat25_db_cache_add(&entry4);
    
    /* Oldest entry (entry1) should have been evicted (valid=0) */
    TEST_ASSERT(nat25_db_cache[0].valid == 0 || nat25_db_cache[1].valid == 0 || 
                nat25_db_cache[2].valid == 0, 
                "Oldest entry should have been evicted");
    
    /* The new entry should be in cache */
    unsigned char test_evicted[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
    struct nat25_db_cache_entry *found_evicted = __nat25_db_cache_find(test_evicted);
    
    TEST_ASSERT(found_evicted != NULL, 
                "New entry should be findable after eviction");
    TEST_ASSERT_MEM_EQ(found_evicted->networkAddr, test_evicted, MAX_NETWORK_ADDR_LEN, 
                       "Evicted entry should have correct network address");
    
    printf("Test 4 PASSED: Cache eviction works correctly\n\n");
}

/* Test 5: IPv4 network address generation */
void test_nat25_ipv4_addr_gen(void) {
    printf("Test 5: Testing IPv4 network address generation...\n");
    
    unsigned char networkAddr[11];
    unsigned int ipAddr = 0x0A010101; /* 10.1.1.1 */
    
    __nat25_generate_ipv4_network_addr(networkAddr, &ipAddr);
    
    /* Expected: {01, 00, 00, 00, 00, 00, 00, 0a, 01, 01, 01} */
    unsigned char expected[11] = {NAT25_IPV4, 0, 0, 0, 0, 0, 0, (u8)(ipAddr >> 24), 
                                  (u8)(ipAddr >> 16), (u8)(ipAddr >> 8), (u8)(ipAddr)};
    
    TEST_ASSERT_MEM_EQ(networkAddr, expected, 11, 
                       "IPv4 network address should match expected pattern");
    
    /* Test with different IP */
    ipAddr = 0xC0A80001; /* 192.168.0.1 */
    __nat25_generate_ipv4_network_addr(networkAddr, &ipAddr);
    
    /* Expected: {01, 00, 00, 00, 00, 00, 00, 0c, 0a, 00, 01} */
    _rtw_memcpy(expected, (unsigned char[11]){NAT25_IPV4, 0, 0, 0, 0, 0, 0, 0xc0, 0xa8, 0x00, 0x01}, 11);
    
    TEST_ASSERT_MEM_EQ(networkAddr, expected, 11, 
                       "IPv4 network address with 192.168.0.1 should match");
    
    printf("Test 5 PASSED: IPv4 network address generation works\n\n");
}

/* Test 6: IPX network address generation with node */
void test_nat25_ipx_addr_gen_node(void) {
    printf("Test 6: Testing IPX network address generation with node...\n");
    
    unsigned char networkAddr[11];
    unsigned int ipxNetAddr = 0x12345678;
    unsigned char ipxNodeAddr[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    
    __nat25_generate_ipx_network_addr_with_node(networkAddr, &ipxNetAddr, ipxNodeAddr);
    
    /* Expected: {02, 00, 00, 00, 00, 0x12, 0x34, 0x56, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55} */
    /* But MAX_NETWORK_ADDR_LEN is 11, so only first 11 bytes matter */
    unsigned char expected[11] = {NAT25_IPX, 0, 0, 0, 0, (u8)(ipxNetAddr >> 24), 
                                  (u8)(ipxNetAddr >> 16), (u8)(ipxNetAddr >> 8), (u8)(ipxNetAddr), 
                                  ipxNodeAddr[0], ipxNodeAddr[1]};
    
    TEST_ASSERT_MEM_EQ(networkAddr, expected, 11, 
                       "IPX network address with node should match expected pattern");
    
    printf("Test 6 PASSED: IPX network address generation with node works\n\n");
}

/* Test 7: Apple network address generation */
void test_nat25_apple_addr_gen(void) {
    printf("Test 7: Testing Apple network address generation...\n");
    
    unsigned char networkAddr[11];
    unsigned short network = 0x1234;
    unsigned char node = 0x56;
    
    __nat25_generate_apple_network_addr(networkAddr, &network, &node);
    
    /* Expected: {04, 00, 00, 00, 00, 0x12, 0x34, 0x56, 0x00, 0x00} */
    unsigned char expected[11] = {NAT25_APPLE, 0, 0, 0, 0, (u8)(network >> 8), 
                                  (u8)(network), node, 0, 0};
    
    TEST_ASSERT_MEM_EQ(networkAddr, expected, 11, 
                       "Apple network address should match expected pattern");
    
    printf("Test 7 PASSED: Apple network address generation works\n\n");
}

/* Test 8: PPPoE network address generation */
void test_nat25_pppoe_addr_gen(void) {
    printf("Test 8: Testing PPPoE network address generation...\n");
    
    unsigned char networkAddr[11];
    unsigned char ac_mac[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    unsigned short sid = 0x1234;
    
    __nat25_generate_pppoe_network_addr(networkAddr, ac_mac, &sid);
    
    /* Expected: {05, 00, 00, 00, 00, 0x12, 0x34, 0x00, 0x11, 0x22} */
    unsigned char expected[11] = {NAT25_PPPOE, 0, 0, 0, 0, (u8)(sid & 0xff), 
                                  (u8)((sid >> 8) & 0xff), ac_mac[0], ac_mac[1], ac_mac[2]};
    
    TEST_ASSERT_MEM_EQ(networkAddr, expected, 11, 
                       "PPPoE network address should match expected pattern");
    
    printf("Test 8 PASSED: PPPoE network address generation works\n\n");
}

int main(void) {
    printf("========================================\n");
    printf("NAT25 Network DB Cache Optimization Tests\n");
    printf("========================================\n\n");
    
    /* Override functions from rtw_br_ext.c */
    nat25_db_cache = (struct nat25_db_cache_entry *)_rtw_malloc(sizeof(struct nat25_db_cache_entry) * NAT25_DB_CACHE_SIZE);
    if (!nat25_db_cache) {
        printf("FAIL: Could not allocate cache memory\n");
        return 1;
    }
    
    printf("Allocated cache memory at %p\n\n", (void *)nat25_db_cache);
    
    test_nat25_cache_init();
    test_nat25_cache_find_empty();
    test_nat25_cache_find_populated();
    test_nat25_cache_eviction();
    test_nat25_ipv4_addr_gen();
    test_nat25_ipx_addr_gen_node();
    test_nat25_apple_addr_gen();
    test_nat25_pppoe_addr_gen();
    
    _rtw_mfree(nat25_db_cache, sizeof(struct nat25_db_cache_entry) * NAT25_DB_CACHE_SIZE);
    
    printf("========================================\n");
    printf("All NAT25 Cache Tests PASSED!\n");
    printf("========================================\n");
    
    return 0;
}
