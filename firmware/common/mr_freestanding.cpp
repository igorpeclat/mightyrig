#include "mr_freestanding.hpp"

#if !defined(__STDC_HOSTED__) || (__STDC_HOSTED__ == 0)
extern "C" {

void* memcpy(void* dst, const void* src, size_t n) {
    return mr::mem::copy(dst, src, n);
}

void* memset(void* dst, int v, size_t n) {
    return mr::mem::set(dst, v, n);
}

int memcmp(const void* a, const void* b, size_t n) {
    return mr::mem::cmp(a, b, n);
}

void __aeabi_memcpy(void* dst, const void* src, size_t n) { mr::mem::copy(dst, src, n); }
void __aeabi_memcpy4(void* dst, const void* src, size_t n) { mr::mem::copy(dst, src, n); }
void __aeabi_memcpy8(void* dst, const void* src, size_t n) { mr::mem::copy(dst, src, n); }
void __aeabi_memclr(void* dst, size_t n) { mr::mem::set(dst, 0, n); }
void __aeabi_memclr4(void* dst, size_t n) { mr::mem::set(dst, 0, n); }
void __aeabi_memclr8(void* dst, size_t n) { mr::mem::set(dst, 0, n); }
void __aeabi_memset(void* dst, size_t n, int c) { mr::mem::set(dst, c, n); }
void __aeabi_memset4(void* dst, size_t n, int c) { mr::mem::set(dst, c, n); }
void __aeabi_memset8(void* dst, size_t n, int c) { mr::mem::set(dst, c, n); }

}  // extern "C"
#endif
