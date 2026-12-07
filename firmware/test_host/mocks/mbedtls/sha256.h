#pragma once
// Mock backed by OpenSSL, exposing both the mbedtls 2.x (_ret) and 3.x names.
#include <cstddef>
#include <cstdint>
#include <openssl/sha.h>
typedef struct { SHA256_CTX c; } mbedtls_sha256_context;
inline void mbedtls_sha256_init(mbedtls_sha256_context*) {}
inline void mbedtls_sha256_free(mbedtls_sha256_context*) {}
inline int mbedtls_sha256_starts(mbedtls_sha256_context* x, int) { SHA256_Init(&x->c); return 0; }
inline int mbedtls_sha256_update(mbedtls_sha256_context* x, const unsigned char* d, size_t n) { SHA256_Update(&x->c, d, n); return 0; }
inline int mbedtls_sha256_finish(mbedtls_sha256_context* x, unsigned char out[32]) { SHA256_Final(out, &x->c); return 0; }
inline int mbedtls_sha256_starts_ret(mbedtls_sha256_context* x, int i) { return mbedtls_sha256_starts(x, i); }
inline int mbedtls_sha256_update_ret(mbedtls_sha256_context* x, const unsigned char* d, size_t n) { return mbedtls_sha256_update(x, d, n); }
inline int mbedtls_sha256_finish_ret(mbedtls_sha256_context* x, unsigned char out[32]) { return mbedtls_sha256_finish(x, out); }
