#ifndef HUFFMAN_HUFFMAN_UTILITY_H
#define HUFFMAN_HUFFMAN_UTILITY_H

#include <stddef.h>

#define MAX(A_, B_) ((A_) > (B_) ? (A_) : (B_))
#define MIN(A_, B_) ((A_) > (B_) ? (B_) : (A_))

#define UNUSED(A) ((void) (A))

#define MEM_KB (1024l)
#define MEM_MB (MEM_KB * MEM_KB)
#define MEM_GB (MEM_KB * MEM_MB)

#define SWAP_INNER_(TEMP_, A_, B_) \
do { \
    (TEMP_) = (A_); \
    (A_) = (B_); \
    (B_) = (TEMP_); \
} while(0)

#define SWAP(TYPE_, A_, B_) \
do { \
    (TYPE_) temp_ = {}; \
    SWAP_INNER_(temp_, A_, B_); \
} while(0)

#define ARRAY_REVERSE(TYPE_, ARR_, LEN_) \
do { \
    TYPE_ temp_ = {}; \
    for (long long i_ = 0; i_ < LEN_/2; i_++) \
        SWAP_INNER_(temp_, ARR_[i_], ARR_[LEN_ - 1 - i_]); \
} while (0)

#define STATIC_SIZE_ARRAY

#if defined(WIN32)
#undef STATIC_SIZE_ARRAY
#define STATIC_SIZE_ARRAY *
#endif

#define STATIC_SIZE_ARRAY_SIZE(SIZE_)

#if defined(__linux__)
#undef STATIC_SIZE_ARRAY_SIZE
#define STATIC_SIZE_ARRAY_SIZE(SIZE_) [static SIZE_]
#endif

void* memrev(void* src, size_t n, size_t size);
const char* strnstr(const char* haystack, size_t haystack_size, const char* needle, size_t needle_size);

#endif // !HUFFMAN_HUFFMAN_UTILITY_H

