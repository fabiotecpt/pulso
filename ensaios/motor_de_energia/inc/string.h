#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void* memset(void* d, int v, size_t n);
void* memcpy(void* d, const void* s, size_t n);
#ifdef __cplusplus
}
#endif
