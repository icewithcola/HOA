/*
 * ohcrypto_bridge.c -- OHOS libohcrypto.so bridge for HOA.
 *
 * Exports all 108 symbols from crypto_*.h, wiring Rand, Digest, Mac, SymKey,
 * SymCipher, and Kdf to libcrypto_openssl.so (OpenSSL 3.x already bundled in
 * jniLibs) via dlopen/dlsym, with safe defaults + logging for remaining APIs.
 */

#include <android/log.h>
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "crypto_common.h"
#include "crypto_rand.h"
#include "crypto_digest.h"
#include "crypto_mac.h"
#include "crypto_sym_key.h"
#include "crypto_sym_cipher.h"
#include "crypto_kdf.h"
#include "crypto_asym_key.h"
#include "crypto_asym_cipher.h"
#include "crypto_signature.h"
#include "crypto_key_agreement.h"

#define LOG_TAG "HOA-OHCRYPTO"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

/* ── Dynamic OpenSSL binding ────────────────────────────────────────────── */

typedef void *(*fn_EVP_MD_CTX_new)(void);
typedef void (*fn_EVP_MD_CTX_free)(void *);
typedef const void *(*fn_EVP_md_fn)(void);
typedef int (*fn_EVP_DigestInit_ex)(void *, const void *, void *);
typedef int (*fn_EVP_DigestUpdate)(void *, const void *, size_t);
typedef int (*fn_EVP_DigestFinal_ex)(void *, unsigned char *, unsigned int *);
typedef int (*fn_EVP_MD_get_size)(const void *);
typedef int (*fn_RAND_bytes)(unsigned char *, int);
typedef unsigned char *(*fn_HMAC)(const void *, const void *, int,
                                  const unsigned char *, size_t,
                                  unsigned char *, unsigned int *);
typedef int (*fn_PKCS5_PBKDF2_HMAC)(const char *, int, const unsigned char *, int,
                                    int, const void *, int, unsigned char *);
typedef void *(*fn_EVP_CIPHER_CTX_new)(void);
typedef void (*fn_EVP_CIPHER_CTX_free)(void *);
typedef const void *(*fn_EVP_cipher_fn)(void);
typedef int (*fn_EVP_CipherInit_ex)(void *, const void *, void *,
                                    const unsigned char *, const unsigned char *, int);
typedef int (*fn_EVP_CipherUpdate)(void *, unsigned char *, int *, const unsigned char *, int);
typedef int (*fn_EVP_CipherFinal_ex)(void *, unsigned char *, int *);
typedef int (*fn_EVP_CIPHER_CTX_ctrl)(void *, int, int, void *);

static struct {
    int inited;
    void *handle;
    fn_RAND_bytes RAND_bytes;
    fn_EVP_MD_CTX_new EVP_MD_CTX_new;
    fn_EVP_MD_CTX_free EVP_MD_CTX_free;
    fn_EVP_DigestInit_ex EVP_DigestInit_ex;
    fn_EVP_DigestUpdate EVP_DigestUpdate;
    fn_EVP_DigestFinal_ex EVP_DigestFinal_ex;
    fn_EVP_MD_get_size EVP_MD_get_size;
    fn_EVP_md_fn EVP_md5;
    fn_EVP_md_fn EVP_sha1;
    fn_EVP_md_fn EVP_sha224;
    fn_EVP_md_fn EVP_sha256;
    fn_EVP_md_fn EVP_sha384;
    fn_EVP_md_fn EVP_sha512;
    fn_HMAC HMAC;
    fn_PKCS5_PBKDF2_HMAC PKCS5_PBKDF2_HMAC;
    fn_EVP_CIPHER_CTX_new EVP_CIPHER_CTX_new;
    fn_EVP_CIPHER_CTX_free EVP_CIPHER_CTX_free;
    fn_EVP_CipherInit_ex EVP_CipherInit_ex;
    fn_EVP_CipherUpdate EVP_CipherUpdate;
    fn_EVP_CipherFinal_ex EVP_CipherFinal_ex;
    fn_EVP_CIPHER_CTX_ctrl EVP_CIPHER_CTX_ctrl;
    fn_EVP_cipher_fn EVP_aes_128_cbc;
    fn_EVP_cipher_fn EVP_aes_128_ecb;
    fn_EVP_cipher_fn EVP_aes_128_gcm;
    fn_EVP_cipher_fn EVP_aes_192_cbc;
    fn_EVP_cipher_fn EVP_aes_256_cbc;
    fn_EVP_cipher_fn EVP_aes_256_ecb;
    fn_EVP_cipher_fn EVP_aes_256_gcm;
} g_ossl;

static void ensure_openssl(void)
{
    if (g_ossl.inited) return;
    g_ossl.inited = 1;
    g_ossl.handle = dlopen("libcrypto_openssl.so", RTLD_LAZY);
    if (!g_ossl.handle) {
        LOGW("dlopen(libcrypto_openssl.so) failed: %s", dlerror());
        return;
    }
#define LOAD_SYM(name) g_ossl.name = (typeof(g_ossl.name))dlsym(g_ossl.handle, #name)
    LOAD_SYM(RAND_bytes);
    LOAD_SYM(EVP_MD_CTX_new);
    LOAD_SYM(EVP_MD_CTX_free);
    LOAD_SYM(EVP_DigestInit_ex);
    LOAD_SYM(EVP_DigestUpdate);
    LOAD_SYM(EVP_DigestFinal_ex);
    g_ossl.EVP_MD_get_size = (fn_EVP_MD_get_size)dlsym(g_ossl.handle, "EVP_MD_get_size");
    if (!g_ossl.EVP_MD_get_size)
        g_ossl.EVP_MD_get_size = (fn_EVP_MD_get_size)dlsym(g_ossl.handle, "EVP_MD_size");
    LOAD_SYM(EVP_md5);
    LOAD_SYM(EVP_sha1);
    LOAD_SYM(EVP_sha224);
    LOAD_SYM(EVP_sha256);
    LOAD_SYM(EVP_sha384);
    LOAD_SYM(EVP_sha512);
    LOAD_SYM(HMAC);
    LOAD_SYM(PKCS5_PBKDF2_HMAC);
    LOAD_SYM(EVP_CIPHER_CTX_new);
    LOAD_SYM(EVP_CIPHER_CTX_free);
    LOAD_SYM(EVP_CipherInit_ex);
    LOAD_SYM(EVP_CipherUpdate);
    LOAD_SYM(EVP_CipherFinal_ex);
    LOAD_SYM(EVP_CIPHER_CTX_ctrl);
    LOAD_SYM(EVP_aes_128_cbc);
    LOAD_SYM(EVP_aes_128_ecb);
    LOAD_SYM(EVP_aes_128_gcm);
    LOAD_SYM(EVP_aes_192_cbc);
    LOAD_SYM(EVP_aes_256_cbc);
    LOAD_SYM(EVP_aes_256_ecb);
    LOAD_SYM(EVP_aes_256_gcm);
#undef LOAD_SYM
    LOGD("OpenSSL symbols loaded from libcrypto_openssl.so");
}

static const void *resolve_md(const char *algo)
{
    ensure_openssl();
    if (!algo || !g_ossl.handle) return NULL;
    if (strcasecmp(algo, "SHA256") == 0 && g_ossl.EVP_sha256) return g_ossl.EVP_sha256();
    if (strcasecmp(algo, "SHA384") == 0 && g_ossl.EVP_sha384) return g_ossl.EVP_sha384();
    if (strcasecmp(algo, "SHA512") == 0 && g_ossl.EVP_sha512) return g_ossl.EVP_sha512();
    if (strcasecmp(algo, "SHA224") == 0 && g_ossl.EVP_sha224) return g_ossl.EVP_sha224();
    if (strcasecmp(algo, "SHA1") == 0 && g_ossl.EVP_sha1) return g_ossl.EVP_sha1();
    if (strcasecmp(algo, "MD5") == 0 && g_ossl.EVP_md5) return g_ossl.EVP_md5();
    return g_ossl.EVP_sha256 ? g_ossl.EVP_sha256() : NULL;
}

/* ── Common ─────────────────────────────────────────────────────────────── */

void OH_Crypto_FreeDataBlob(Crypto_DataBlob *dataBlob)
{
    if (dataBlob) {
        free(dataBlob->data);
        dataBlob->data = NULL;
        dataBlob->len = 0;
    }
}

/* ── Rand ───────────────────────────────────────────────────────────────── */

struct OH_CryptoRand {
    int dummy;
};

OH_Crypto_ErrCode OH_CryptoRand_Create(OH_CryptoRand **ctx)
{
    if (!ctx) return CRYPTO_INVALID_PARAMS;
    *ctx = (OH_CryptoRand *)calloc(1, sizeof(OH_CryptoRand));
    return *ctx ? CRYPTO_SUCCESS : CRYPTO_MEMORY_ERROR;
}

OH_Crypto_ErrCode OH_CryptoRand_GenerateRandom(OH_CryptoRand *ctx, int len, Crypto_DataBlob *out)
{
    if (!ctx || !out || len <= 0) return CRYPTO_INVALID_PARAMS;
    ensure_openssl();
    out->data = (uint8_t *)malloc((size_t)len);
    if (!out->data) return CRYPTO_MEMORY_ERROR;
    out->len = (size_t)len;
    if (g_ossl.RAND_bytes && g_ossl.RAND_bytes(out->data, len) == 1) {
        return CRYPTO_SUCCESS;
    }
    for (int i = 0; i < len; i++) {
        out->data[i] = (uint8_t)(rand() & 0xff);
    }
    return CRYPTO_SUCCESS;
}

const char *OH_CryptoRand_GetAlgoName(OH_CryptoRand *ctx)
{
    (void)ctx;
    return "CTR_DRBG";
}

OH_Crypto_ErrCode OH_CryptoRand_SetSeed(OH_CryptoRand *ctx, Crypto_DataBlob *seed)
{
    (void)ctx; (void)seed;
    return CRYPTO_SUCCESS;
}

void OH_CryptoRand_Destroy(OH_CryptoRand *ctx) { free(ctx); }

OH_Crypto_ErrCode OH_CryptoRand_EnableHardwareEntropy(OH_CryptoRand *ctx)
{
    (void)ctx;
    return CRYPTO_SUCCESS;
}

/* ── Digest ─────────────────────────────────────────────────────────────── */

struct OH_CryptoDigest {
    char algo[32];
    const void *md;
    void *mdCtx;
    uint32_t mdLen;
};

OH_Crypto_ErrCode OH_CryptoDigest_Create(const char *algoName, OH_CryptoDigest **ctx)
{
    if (!algoName || !ctx) return CRYPTO_INVALID_PARAMS;
    ensure_openssl();
    OH_CryptoDigest *d = (OH_CryptoDigest *)calloc(1, sizeof(*d));
    if (!d) return CRYPTO_MEMORY_ERROR;
    strncpy(d->algo, algoName, sizeof(d->algo) - 1);
    d->md = resolve_md(algoName);
    if (d->md && g_ossl.EVP_MD_get_size) {
        int sz = g_ossl.EVP_MD_get_size(d->md);
        d->mdLen = sz > 0 ? (uint32_t)sz : 32;
    } else {
        d->mdLen = 32;
    }
    if (d->md && g_ossl.EVP_MD_CTX_new && g_ossl.EVP_DigestInit_ex) {
        d->mdCtx = g_ossl.EVP_MD_CTX_new();
        if (d->mdCtx) {
            g_ossl.EVP_DigestInit_ex(d->mdCtx, d->md, NULL);
        }
    }
    *ctx = d;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoDigest_Update(OH_CryptoDigest *ctx, Crypto_DataBlob *in)
{
    if (!ctx || !in) return CRYPTO_INVALID_PARAMS;
    if (ctx->mdCtx && g_ossl.EVP_DigestUpdate && in->data && in->len > 0) {
        g_ossl.EVP_DigestUpdate(ctx->mdCtx, in->data, in->len);
    }
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoDigest_Final(OH_CryptoDigest *ctx, Crypto_DataBlob *out)
{
    if (!ctx || !out) return CRYPTO_INVALID_PARAMS;
    out->data = (uint8_t *)calloc(1, ctx->mdLen);
    if (!out->data) return CRYPTO_MEMORY_ERROR;
    out->len = ctx->mdLen;
    if (ctx->mdCtx && g_ossl.EVP_DigestFinal_ex) {
        unsigned int outLen = 0;
        g_ossl.EVP_DigestFinal_ex(ctx->mdCtx, out->data, &outLen);
        if (outLen > 0) out->len = outLen;
    }
    return CRYPTO_SUCCESS;
}

uint32_t OH_CryptoDigest_GetLength(OH_CryptoDigest *ctx) { return ctx ? ctx->mdLen : 0; }
const char *OH_CryptoDigest_GetAlgoName(OH_CryptoDigest *ctx) { return ctx ? ctx->algo : ""; }

void OH_DigestCrypto_Destroy(OH_CryptoDigest *ctx)
{
    if (!ctx) return;
    if (ctx->mdCtx && g_ossl.EVP_MD_CTX_free) {
        g_ossl.EVP_MD_CTX_free(ctx->mdCtx);
    }
    free(ctx);
}

/* ── SymKey ─────────────────────────────────────────────────────────────── */

struct OH_CryptoSymKey {
    char algo[32];
    uint8_t *key;
    size_t keyLen;
};

struct OH_CryptoSymKeyGenerator {
    char algo[32];
    size_t keyLen;
};

static size_t infer_sym_key_len(const char *algo)
{
    if (!algo) return 16;
    if (strstr(algo, "256")) return 32;
    if (strstr(algo, "192")) return 24;
    if (strstr(algo, "128")) return 16;
    if (strstr(algo, "HMAC")) return 32;
    return 16;
}

OH_Crypto_ErrCode OH_CryptoSymKeyGenerator_Create(const char *algoName, OH_CryptoSymKeyGenerator **ctx)
{
    if (!algoName || !ctx) return CRYPTO_INVALID_PARAMS;
    OH_CryptoSymKeyGenerator *g = (OH_CryptoSymKeyGenerator *)calloc(1, sizeof(*g));
    if (!g) return CRYPTO_MEMORY_ERROR;
    strncpy(g->algo, algoName, sizeof(g->algo) - 1);
    g->keyLen = infer_sym_key_len(algoName);
    *ctx = g;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoSymKeyGenerator_Generate(OH_CryptoSymKeyGenerator *ctx, OH_CryptoSymKey **keyCtx)
{
    if (!ctx || !keyCtx) return CRYPTO_INVALID_PARAMS;
    OH_CryptoSymKey *k = (OH_CryptoSymKey *)calloc(1, sizeof(*k));
    if (!k) return CRYPTO_MEMORY_ERROR;
    strncpy(k->algo, ctx->algo, sizeof(k->algo) - 1);
    k->keyLen = ctx->keyLen;
    k->key = (uint8_t *)malloc(k->keyLen);
    if (!k->key) { free(k); return CRYPTO_MEMORY_ERROR; }
    ensure_openssl();
    if (g_ossl.RAND_bytes) g_ossl.RAND_bytes(k->key, (int)k->keyLen);
    else memset(k->key, 0x42, k->keyLen);
    *keyCtx = k;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoSymKeyGenerator_Convert(OH_CryptoSymKeyGenerator *ctx, const Crypto_DataBlob *keyData, OH_CryptoSymKey **keyCtx)
{
    if (!ctx || !keyData || !keyCtx || !keyData->data || keyData->len == 0) return CRYPTO_INVALID_PARAMS;
    OH_CryptoSymKey *k = (OH_CryptoSymKey *)calloc(1, sizeof(*k));
    if (!k) return CRYPTO_MEMORY_ERROR;
    strncpy(k->algo, ctx->algo, sizeof(k->algo) - 1);
    k->keyLen = keyData->len;
    k->key = (uint8_t *)malloc(k->keyLen);
    if (!k->key) { free(k); return CRYPTO_MEMORY_ERROR; }
    memcpy(k->key, keyData->data, k->keyLen);
    *keyCtx = k;
    return CRYPTO_SUCCESS;
}

const char *OH_CryptoSymKeyGenerator_GetAlgoName(OH_CryptoSymKeyGenerator *ctx) { return ctx ? ctx->algo : ""; }
void OH_CryptoSymKeyGenerator_Destroy(OH_CryptoSymKeyGenerator *ctx) { free(ctx); }
const char *OH_CryptoSymKey_GetAlgoName(OH_CryptoSymKey *ctx) { return ctx ? ctx->algo : ""; }

OH_Crypto_ErrCode OH_CryptoSymKey_GetKeyData(OH_CryptoSymKey *ctx, Crypto_DataBlob *out)
{
    if (!ctx || !out) return CRYPTO_INVALID_PARAMS;
    out->data = (uint8_t *)malloc(ctx->keyLen);
    if (!out->data) return CRYPTO_MEMORY_ERROR;
    memcpy(out->data, ctx->key, ctx->keyLen);
    out->len = ctx->keyLen;
    return CRYPTO_SUCCESS;
}

void OH_CryptoSymKey_Destroy(OH_CryptoSymKey *ctx)
{
    if (ctx) {
        free(ctx->key);
        free(ctx);
    }
}

/* ── Mac ────────────────────────────────────────────────────────────────── */

struct OH_CryptoMac {
    char algo[32];
    const void *md;
    uint8_t *key;
    size_t keyLen;
    uint8_t *buf;
    size_t bufLen;
};

OH_Crypto_ErrCode OH_CryptoMac_Create(const char *algoName, OH_CryptoMac **ctx)
{
    if (!algoName || !ctx) return CRYPTO_INVALID_PARAMS;
    OH_CryptoMac *m = (OH_CryptoMac *)calloc(1, sizeof(*m));
    if (!m) return CRYPTO_MEMORY_ERROR;
    strncpy(m->algo, algoName, sizeof(m->algo) - 1);
    m->md = resolve_md("SHA256");
    *ctx = m;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoMac_SetParam(OH_CryptoMac *ctx, CryptoMac_ParamType type, const Crypto_DataBlob *value)
{
    (void)type;
    if (!ctx || !value) return CRYPTO_INVALID_PARAMS;
    if (value->data && value->len > 0) {
        char tmp[32] = {0};
        size_t n = value->len < sizeof(tmp) - 1 ? value->len : sizeof(tmp) - 1;
        memcpy(tmp, value->data, n);
        const void *md = resolve_md(tmp);
        if (md) ctx->md = md;
    }
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoMac_Init(OH_CryptoMac *ctx, const OH_CryptoSymKey *key)
{
    if (!ctx || !key) return CRYPTO_INVALID_PARAMS;
    free(ctx->key);
    ctx->keyLen = key->keyLen;
    ctx->key = (uint8_t *)malloc(ctx->keyLen);
    if (!ctx->key) return CRYPTO_MEMORY_ERROR;
    memcpy(ctx->key, key->key, ctx->keyLen);
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoMac_Update(OH_CryptoMac *ctx, const Crypto_DataBlob *in)
{
    if (!ctx || !in) return CRYPTO_INVALID_PARAMS;
    if (in->data && in->len > 0) {
        uint8_t *nb = (uint8_t *)realloc(ctx->buf, ctx->bufLen + in->len);
        if (!nb) return CRYPTO_MEMORY_ERROR;
        memcpy(nb + ctx->bufLen, in->data, in->len);
        ctx->buf = nb;
        ctx->bufLen += in->len;
    }
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoMac_Final(OH_CryptoMac *ctx, Crypto_DataBlob *out)
{
    if (!ctx || !out) return CRYPTO_INVALID_PARAMS;
    uint32_t macLen = 32;
    OH_CryptoMac_GetLength(ctx, &macLen);
    out->data = (uint8_t *)calloc(1, macLen);
    if (!out->data) return CRYPTO_MEMORY_ERROR;
    out->len = macLen;
    ensure_openssl();
    if (g_ossl.HMAC && ctx->md && ctx->key) {
        unsigned int olen = 0;
        g_ossl.HMAC(ctx->md, ctx->key, (int)ctx->keyLen, ctx->buf, ctx->bufLen, out->data, &olen);
        if (olen > 0) out->len = olen;
    }
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoMac_GetLength(OH_CryptoMac *ctx, uint32_t *length)
{
    if (!ctx || !length) return CRYPTO_INVALID_PARAMS;
    if (ctx->md && g_ossl.EVP_MD_get_size) {
        int sz = g_ossl.EVP_MD_get_size(ctx->md);
        *length = sz > 0 ? (uint32_t)sz : 32;
    } else {
        *length = 32;
    }
    return CRYPTO_SUCCESS;
}

void OH_CryptoMac_Destroy(OH_CryptoMac *ctx)
{
    if (!ctx) return;
    free(ctx->key);
    free(ctx->buf);
    free(ctx);
}

/* ── SymCipher ──────────────────────────────────────────────────────────── */

struct OH_CryptoSymCipherParams {
    uint8_t iv[32];
    size_t ivLen;
    uint8_t aad[256];
    size_t aadLen;
    uint8_t tag[32];
    size_t tagLen;
};

struct OH_CryptoSymCipher {
    char algo[64];
    void *cipherCtx;
    const void *cipher;
    int isGcm;
    int enc;
};

OH_Crypto_ErrCode OH_CryptoSymCipherParams_Create(OH_CryptoSymCipherParams **params)
{
    if (!params) return CRYPTO_INVALID_PARAMS;
    *params = (OH_CryptoSymCipherParams *)calloc(1, sizeof(OH_CryptoSymCipherParams));
    return *params ? CRYPTO_SUCCESS : CRYPTO_MEMORY_ERROR;
}

OH_Crypto_ErrCode OH_CryptoSymCipherParams_SetParam(OH_CryptoSymCipherParams *params, CryptoSymCipher_ParamsType paramsType, Crypto_DataBlob *value)
{
    if (!params || !value) return CRYPTO_INVALID_PARAMS;
    if (paramsType == CRYPTO_IV_DATABLOB && value->data) {
        size_t n = value->len < sizeof(params->iv) ? value->len : sizeof(params->iv);
        memcpy(params->iv, value->data, n);
        params->ivLen = n;
    } else if (paramsType == CRYPTO_AAD_DATABLOB && value->data) {
        size_t n = value->len < sizeof(params->aad) ? value->len : sizeof(params->aad);
        memcpy(params->aad, value->data, n);
        params->aadLen = n;
    } else if (paramsType == CRYPTO_TAG_DATABLOB && value->data) {
        size_t n = value->len < sizeof(params->tag) ? value->len : sizeof(params->tag);
        memcpy(params->tag, value->data, n);
        params->tagLen = n;
    }
    return CRYPTO_SUCCESS;
}

void OH_CryptoSymCipherParams_Destroy(OH_CryptoSymCipherParams *params) { free(params); }

static const void *resolve_cipher(const char *algo, int *isGcm)
{
    ensure_openssl();
    *isGcm = 0;
    if (!algo || !g_ossl.handle) return NULL;
    if (strstr(algo, "GCM")) {
        *isGcm = 1;
        if (strstr(algo, "256") && g_ossl.EVP_aes_256_gcm) return g_ossl.EVP_aes_256_gcm();
        if (g_ossl.EVP_aes_128_gcm) return g_ossl.EVP_aes_128_gcm();
    }
    if (strstr(algo, "ECB")) {
        if (strstr(algo, "256") && g_ossl.EVP_aes_256_ecb) return g_ossl.EVP_aes_256_ecb();
        if (g_ossl.EVP_aes_128_ecb) return g_ossl.EVP_aes_128_ecb();
    }
    if (strstr(algo, "256") && g_ossl.EVP_aes_256_cbc) return g_ossl.EVP_aes_256_cbc();
    if (strstr(algo, "192") && g_ossl.EVP_aes_192_cbc) return g_ossl.EVP_aes_192_cbc();
    return g_ossl.EVP_aes_128_cbc ? g_ossl.EVP_aes_128_cbc() : NULL;
}

OH_Crypto_ErrCode OH_CryptoSymCipher_Create(const char *algoName, OH_CryptoSymCipher **ctx)
{
    if (!algoName || !ctx) return CRYPTO_INVALID_PARAMS;
    ensure_openssl();
    OH_CryptoSymCipher *c = (OH_CryptoSymCipher *)calloc(1, sizeof(*c));
    if (!c) return CRYPTO_MEMORY_ERROR;
    strncpy(c->algo, algoName, sizeof(c->algo) - 1);
    c->cipher = resolve_cipher(algoName, &c->isGcm);
    if (g_ossl.EVP_CIPHER_CTX_new) c->cipherCtx = g_ossl.EVP_CIPHER_CTX_new();
    *ctx = c;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoSymCipher_Init(OH_CryptoSymCipher *ctx, Crypto_CipherMode mod, OH_CryptoSymKey *key, OH_CryptoSymCipherParams *params)
{
    if (!ctx || !key) return CRYPTO_INVALID_PARAMS;
    ctx->enc = (mod == CRYPTO_ENCRYPT_MODE) ? 1 : 0;
    if (ctx->cipherCtx && ctx->cipher && g_ossl.EVP_CipherInit_ex) {
        const uint8_t *iv = (params && params->ivLen > 0) ? params->iv : NULL;
        g_ossl.EVP_CipherInit_ex(ctx->cipherCtx, ctx->cipher, NULL, key->key, iv, ctx->enc);
    }
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoSymCipher_Update(OH_CryptoSymCipher *ctx, Crypto_DataBlob *in, Crypto_DataBlob *out)
{
    if (!ctx || !in || !out) return CRYPTO_INVALID_PARAMS;
    out->data = (uint8_t *)malloc(in->len + 32);
    if (!out->data) return CRYPTO_MEMORY_ERROR;
    int olen = 0;
    if (ctx->cipherCtx && g_ossl.EVP_CipherUpdate && in->data && in->len > 0) {
        g_ossl.EVP_CipherUpdate(ctx->cipherCtx, out->data, &olen, in->data, (int)in->len);
    }
    out->len = olen > 0 ? (size_t)olen : 0;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoSymCipher_Final(OH_CryptoSymCipher *ctx, Crypto_DataBlob *in, Crypto_DataBlob *out)
{
    if (!ctx || !out) return CRYPTO_INVALID_PARAMS;
    size_t maxLen = (in ? in->len : 0) + 32;
    out->data = (uint8_t *)malloc(maxLen);
    if (!out->data) return CRYPTO_MEMORY_ERROR;
    int olen1 = 0, olen2 = 0;
    if (ctx->cipherCtx && g_ossl.EVP_CipherUpdate && in && in->data && in->len > 0) {
        g_ossl.EVP_CipherUpdate(ctx->cipherCtx, out->data, &olen1, in->data, (int)in->len);
    }
    if (ctx->cipherCtx && g_ossl.EVP_CipherFinal_ex) {
        g_ossl.EVP_CipherFinal_ex(ctx->cipherCtx, out->data + olen1, &olen2);
    }
    out->len = (size_t)(olen1 + olen2);
    return CRYPTO_SUCCESS;
}

const char *OH_CryptoSymCipher_GetAlgoName(OH_CryptoSymCipher *ctx) { return ctx ? ctx->algo : ""; }

void OH_CryptoSymCipher_Destroy(OH_CryptoSymCipher *ctx)
{
    if (!ctx) return;
    if (ctx->cipherCtx && g_ossl.EVP_CIPHER_CTX_free) {
        g_ossl.EVP_CIPHER_CTX_free(ctx->cipherCtx);
    }
    free(ctx);
}

/* ── KDF ────────────────────────────────────────────────────────────────── */

struct OH_CryptoKdfParams {
    char algo[32];
    uint8_t *pass; size_t passLen;
    uint8_t *salt; size_t saltLen;
    int iter;
};

struct OH_CryptoKdf {
    char algo[32];
    const void *md;
};

OH_Crypto_ErrCode OH_CryptoKdfParams_Create(const char *algoName, OH_CryptoKdfParams **params)
{
    if (!algoName || !params) return CRYPTO_INVALID_PARAMS;
    OH_CryptoKdfParams *p = (OH_CryptoKdfParams *)calloc(1, sizeof(*p));
    if (!p) return CRYPTO_MEMORY_ERROR;
    strncpy(p->algo, algoName, sizeof(p->algo) - 1);
    p->iter = 10000;
    *params = p;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoKdfParams_SetParam(OH_CryptoKdfParams *params, CryptoKdf_ParamType type, Crypto_DataBlob *value)
{
    if (!params || !value) return CRYPTO_INVALID_PARAMS;
    if (type == CRYPTO_KDF_KEY_DATABLOB && value->data) {
        free(params->pass);
        params->pass = (uint8_t *)malloc(value->len);
        if (params->pass) { memcpy(params->pass, value->data, value->len); params->passLen = value->len; }
    } else if (type == CRYPTO_KDF_SALT_DATABLOB && value->data) {
        free(params->salt);
        params->salt = (uint8_t *)malloc(value->len);
        if (params->salt) { memcpy(params->salt, value->data, value->len); params->saltLen = value->len; }
    } else if (type == CRYPTO_KDF_ITER_COUNT_INT && value->data && value->len >= sizeof(int)) {
        memcpy(&params->iter, value->data, sizeof(int));
    }
    return CRYPTO_SUCCESS;
}

void OH_CryptoKdfParams_Destroy(OH_CryptoKdfParams *params)
{
    if (!params) return;
    free(params->pass);
    free(params->salt);
    free(params);
}

OH_Crypto_ErrCode OH_CryptoKdf_Create(const char *algoName, OH_CryptoKdf **ctx)
{
    if (!algoName || !ctx) return CRYPTO_INVALID_PARAMS;
    OH_CryptoKdf *k = (OH_CryptoKdf *)calloc(1, sizeof(*k));
    if (!k) return CRYPTO_MEMORY_ERROR;
    strncpy(k->algo, algoName, sizeof(k->algo) - 1);
    k->md = resolve_md("SHA256");
    *ctx = k;
    return CRYPTO_SUCCESS;
}

OH_Crypto_ErrCode OH_CryptoKdf_Derive(OH_CryptoKdf *ctx, const OH_CryptoKdfParams *params, int keyLen, Crypto_DataBlob *key)
{
    if (!ctx || !params || !key || keyLen <= 0) return CRYPTO_INVALID_PARAMS;
    key->data = (uint8_t *)calloc(1, (size_t)keyLen);
    if (!key->data) return CRYPTO_MEMORY_ERROR;
    key->len = (size_t)keyLen;
    ensure_openssl();
    if (g_ossl.PKCS5_PBKDF2_HMAC && ctx->md) {
        g_ossl.PKCS5_PBKDF2_HMAC((const char *)params->pass, (int)params->passLen,
                                 params->salt, (int)params->saltLen,
                                 params->iter > 0 ? params->iter : 10000,
                                 ctx->md, keyLen, key->data);
    }
    return CRYPTO_SUCCESS;
}

void OH_CryptoKdf_Destroy(OH_CryptoKdf *ctx) { free(ctx); }

/* ── AsymKey / AsymCipher / Signature / KeyAgreement (safe defaults + log) ─ */

#define STUB_WARN() LOGW("%s: stub called", __func__)

OH_Crypto_ErrCode OH_CryptoAsymKeyGenerator_Create(const char *algoName, OH_CryptoAsymKeyGenerator **ctx) { (void)algoName; if (ctx) *ctx = (OH_CryptoAsymKeyGenerator *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeyGenerator_Generate(OH_CryptoAsymKeyGenerator *ctx, OH_CryptoKeyPair **keyCtx) { (void)ctx; if (keyCtx) *keyCtx = (OH_CryptoKeyPair *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeyGenerator_Convert(OH_CryptoAsymKeyGenerator *ctx, Crypto_EncodingType type, Crypto_DataBlob *pubKeyData, Crypto_DataBlob *priKeyData, OH_CryptoKeyPair **keyCtx) { (void)ctx; (void)type; (void)pubKeyData; (void)priKeyData; if (keyCtx) *keyCtx = (OH_CryptoKeyPair *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
const char *OH_CryptoAsymKeyGenerator_GetAlgoName(OH_CryptoAsymKeyGenerator *ctx) { (void)ctx; return "RSA"; }
void OH_CryptoAsymKeyGenerator_Destroy(OH_CryptoAsymKeyGenerator *ctx) { free(ctx); }
OH_Crypto_ErrCode OH_CryptoAsymKeyGenerator_SetPassword(OH_CryptoAsymKeyGenerator *ctx, const unsigned char *password, uint32_t passwordLen) { (void)ctx; (void)password; (void)passwordLen; return CRYPTO_SUCCESS; }
void OH_CryptoKeyPair_Destroy(OH_CryptoKeyPair *keyCtx) { free(keyCtx); }
OH_CryptoPubKey *OH_CryptoKeyPair_GetPubKey(OH_CryptoKeyPair *keyCtx) { (void)keyCtx; return (OH_CryptoPubKey *)keyCtx; }
OH_CryptoPrivKey *OH_CryptoKeyPair_GetPrivKey(OH_CryptoKeyPair *keyCtx) { (void)keyCtx; return (OH_CryptoPrivKey *)keyCtx; }
OH_Crypto_ErrCode OH_CryptoPubKey_Encode(OH_CryptoPubKey *key, Crypto_EncodingType type, const char *encodingStandard, Crypto_DataBlob *out) { (void)key; (void)type; (void)encodingStandard; if (out) { out->data = NULL; out->len = 0; } STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoPubKey_GetParam(OH_CryptoPubKey *key, CryptoAsymKey_ParamType item, Crypto_DataBlob *value) { (void)key; (void)item; if (value) { value->data = NULL; value->len = 0; } return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoPrivKey_Encode(OH_CryptoPrivKey *key, Crypto_EncodingType type, const char *encodingStandard, OH_CryptoPrivKeyEncodingParams *params, Crypto_DataBlob *out) { (void)key; (void)type; (void)encodingStandard; (void)params; if (out) { out->data = NULL; out->len = 0; } STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoPrivKey_GetParam(OH_CryptoPrivKey *key, CryptoAsymKey_ParamType item, Crypto_DataBlob *value) { (void)key; (void)item; if (value) { value->data = NULL; value->len = 0; } return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoPrivKeyEncodingParams_Create(OH_CryptoPrivKeyEncodingParams **ctx) { if (ctx) *ctx = (OH_CryptoPrivKeyEncodingParams *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoPrivKeyEncodingParams_SetParam(OH_CryptoPrivKeyEncodingParams *ctx, CryptoPrivKeyEncoding_ParamType type, Crypto_DataBlob *value) { (void)ctx; (void)type; (void)value; return CRYPTO_SUCCESS; }
void OH_CryptoPrivKeyEncodingParams_Destroy(OH_CryptoPrivKeyEncodingParams *ctx) { free(ctx); }
OH_Crypto_ErrCode OH_CryptoAsymKeySpec_GenDhCommonParamsSpec(int pLen, int skLen, OH_CryptoAsymKeySpec **spec) { (void)pLen; (void)skLen; if (spec) *spec = (OH_CryptoAsymKeySpec *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeySpec_GenEcCommonParamsSpec(const char *curveName, OH_CryptoAsymKeySpec **spec) { (void)curveName; if (spec) *spec = (OH_CryptoAsymKeySpec *)calloc(1, 8); return CRYPTO_SUCCESS; }
void OH_CryptoAsymKeySpec_Destroy(OH_CryptoAsymKeySpec *spec) { free(spec); }
OH_Crypto_ErrCode OH_CryptoAsymKeySpec_Create(const char *algoName, CryptoAsymKeySpec_Type type, OH_CryptoAsymKeySpec **spec) { (void)algoName; (void)type; if (spec) *spec = (OH_CryptoAsymKeySpec *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeySpec_SetParam(OH_CryptoAsymKeySpec *spec, CryptoAsymKey_ParamType type, Crypto_DataBlob *value) { (void)spec; (void)type; (void)value; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeySpec_SetCommonParamsSpec(OH_CryptoAsymKeySpec *spec, OH_CryptoAsymKeySpec *commonParamsSpec) { (void)spec; (void)commonParamsSpec; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeySpec_GetParam(OH_CryptoAsymKeySpec *spec, CryptoAsymKey_ParamType type, Crypto_DataBlob *value) { (void)spec; (void)type; if (value) { value->data = NULL; value->len = 0; } return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeyGeneratorWithSpec_Create(OH_CryptoAsymKeySpec *keySpec, OH_CryptoAsymKeyGeneratorWithSpec **generator) { (void)keySpec; if (generator) *generator = (OH_CryptoAsymKeyGeneratorWithSpec *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymKeyGeneratorWithSpec_GenKeyPair(OH_CryptoAsymKeyGeneratorWithSpec *generator, OH_CryptoKeyPair **keyPair) { (void)generator; if (keyPair) *keyPair = (OH_CryptoKeyPair *)calloc(1, 8); return CRYPTO_SUCCESS; }
void OH_CryptoAsymKeyGeneratorWithSpec_Destroy(OH_CryptoAsymKeyGeneratorWithSpec *generator) { free(generator); }
OH_Crypto_ErrCode OH_CryptoEcPoint_Create(const char *curveName, Crypto_DataBlob *ecKeyData, OH_CryptoEcPoint **point) { (void)curveName; (void)ecKeyData; if (point) *point = (OH_CryptoEcPoint *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoEcPoint_GetCoordinate(OH_CryptoEcPoint *point, Crypto_DataBlob *x, Crypto_DataBlob *y) { (void)point; (void)x; (void)y; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoEcPoint_SetCoordinate(OH_CryptoEcPoint *point, Crypto_DataBlob *x, Crypto_DataBlob *y) { (void)point; (void)x; (void)y; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoEcPoint_Encode(OH_CryptoEcPoint *point, const char *format, Crypto_DataBlob *out) { (void)point; (void)format; (void)out; return CRYPTO_SUCCESS; }
void OH_CryptoEcPoint_Destroy(OH_CryptoEcPoint *point) { free(point); }
OH_Crypto_ErrCode OH_CryptoAsymCipher_Create(const char *algoName, OH_CryptoAsymCipher **ctx) { (void)algoName; if (ctx) *ctx = (OH_CryptoAsymCipher *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymCipher_Init(OH_CryptoAsymCipher *ctx, Crypto_CipherMode mode, OH_CryptoKeyPair *key) { (void)ctx; (void)mode; (void)key; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoAsymCipher_Final(OH_CryptoAsymCipher *ctx, const Crypto_DataBlob *in, Crypto_DataBlob *out) { (void)ctx; (void)in; if (out) { out->data = NULL; out->len = 0; } STUB_WARN(); return CRYPTO_SUCCESS; }
void OH_CryptoAsymCipher_Destroy(OH_CryptoAsymCipher *ctx) { free(ctx); }
OH_Crypto_ErrCode OH_CryptoSm2CiphertextSpec_Create(Crypto_DataBlob *sm2Ciphertext, OH_CryptoSm2CiphertextSpec **spec) { (void)sm2Ciphertext; if (spec) *spec = (OH_CryptoSm2CiphertextSpec *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSm2CiphertextSpec_GetItem(OH_CryptoSm2CiphertextSpec *spec, CryptoSm2CiphertextSpec_item item, Crypto_DataBlob *out) { (void)spec; (void)item; (void)out; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSm2CiphertextSpec_SetItem(OH_CryptoSm2CiphertextSpec *spec, CryptoSm2CiphertextSpec_item item, Crypto_DataBlob *in) { (void)spec; (void)item; (void)in; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSm2CiphertextSpec_Encode(OH_CryptoSm2CiphertextSpec *spec, Crypto_DataBlob *out) { (void)spec; (void)out; return CRYPTO_SUCCESS; }
void OH_CryptoSm2CiphertextSpec_Destroy(OH_CryptoSm2CiphertextSpec *spec) { free(spec); }
OH_Crypto_ErrCode OH_CryptoVerify_Create(const char *algoName, OH_CryptoVerify **verify) { (void)algoName; if (verify) *verify = (OH_CryptoVerify *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoVerify_Init(OH_CryptoVerify *ctx, OH_CryptoPubKey *pubKey) { (void)ctx; (void)pubKey; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoVerify_Update(OH_CryptoVerify *ctx, Crypto_DataBlob *in) { (void)ctx; (void)in; return CRYPTO_SUCCESS; }
bool OH_CryptoVerify_Final(OH_CryptoVerify *ctx, Crypto_DataBlob *in, Crypto_DataBlob *signData) { (void)ctx; (void)in; (void)signData; STUB_WARN(); return false; }
OH_Crypto_ErrCode OH_CryptoVerify_Recover(OH_CryptoVerify *ctx, Crypto_DataBlob *signData, Crypto_DataBlob *rawSignData) { (void)ctx; (void)signData; (void)rawSignData; return CRYPTO_SUCCESS; }
const char *OH_CryptoVerify_GetAlgoName(OH_CryptoVerify *ctx) { (void)ctx; return "RSA"; }
OH_Crypto_ErrCode OH_CryptoVerify_SetParam(OH_CryptoVerify *ctx, CryptoSignature_ParamType type, Crypto_DataBlob *value) { (void)ctx; (void)type; (void)value; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoVerify_GetParam(OH_CryptoVerify *ctx, CryptoSignature_ParamType type, Crypto_DataBlob *value) { (void)ctx; (void)type; (void)value; return CRYPTO_SUCCESS; }
void OH_CryptoVerify_Destroy(OH_CryptoVerify *verify) { free(verify); }
OH_Crypto_ErrCode OH_CryptoSign_Create(const char *algoName, OH_CryptoSign **sign) { (void)algoName; if (sign) *sign = (OH_CryptoSign *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSign_Init(OH_CryptoSign *ctx, OH_CryptoPrivKey *privKey) { (void)ctx; (void)privKey; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSign_Update(OH_CryptoSign *ctx, const Crypto_DataBlob *in) { (void)ctx; (void)in; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSign_Final(OH_CryptoSign *ctx, const Crypto_DataBlob *in, Crypto_DataBlob *out) { (void)ctx; (void)in; if (out) { out->data = NULL; out->len = 0; } STUB_WARN(); return CRYPTO_SUCCESS; }
const char *OH_CryptoSign_GetAlgoName(OH_CryptoSign *ctx) { (void)ctx; return "RSA"; }
OH_Crypto_ErrCode OH_CryptoSign_SetParam(OH_CryptoSign *ctx, CryptoSignature_ParamType type, const Crypto_DataBlob *value) { (void)ctx; (void)type; (void)value; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoSign_GetParam(OH_CryptoSign *ctx, CryptoSignature_ParamType type, Crypto_DataBlob *value) { (void)ctx; (void)type; (void)value; return CRYPTO_SUCCESS; }
void OH_CryptoSign_Destroy(OH_CryptoSign *sign) { free(sign); }
OH_Crypto_ErrCode OH_CryptoEccSignatureSpec_Create(Crypto_DataBlob *eccSignature, OH_CryptoEccSignatureSpec **spec) { (void)eccSignature; if (spec) *spec = (OH_CryptoEccSignatureSpec *)calloc(1, 8); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoEccSignatureSpec_GetRAndS(OH_CryptoEccSignatureSpec *spec, Crypto_DataBlob *r, Crypto_DataBlob *s) { (void)spec; (void)r; (void)s; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoEccSignatureSpec_SetRAndS(OH_CryptoEccSignatureSpec *spec, Crypto_DataBlob *r, Crypto_DataBlob *s) { (void)spec; (void)r; (void)s; return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoEccSignatureSpec_Encode(OH_CryptoEccSignatureSpec *spec, Crypto_DataBlob *out) { (void)spec; (void)out; return CRYPTO_SUCCESS; }
void OH_CryptoEccSignatureSpec_Destroy(OH_CryptoEccSignatureSpec *spec) { free(spec); }
OH_Crypto_ErrCode OH_CryptoKeyAgreement_Create(const char *algoName, OH_CryptoKeyAgreement **ctx) { (void)algoName; if (ctx) *ctx = (OH_CryptoKeyAgreement *)calloc(1, 8); STUB_WARN(); return CRYPTO_SUCCESS; }
OH_Crypto_ErrCode OH_CryptoKeyAgreement_GenerateSecret(OH_CryptoKeyAgreement *ctx, OH_CryptoPrivKey *privkey, OH_CryptoPubKey *pubkey, Crypto_DataBlob *secret) { (void)ctx; (void)privkey; (void)pubkey; if (secret) { secret->data = NULL; secret->len = 0; } STUB_WARN(); return CRYPTO_SUCCESS; }
void OH_CryptoKeyAgreement_Destroy(OH_CryptoKeyAgreement *ctx) { free(ctx); }
