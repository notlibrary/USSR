/* Shared verifier format. Each service loads its own operator and salt. */
#ifndef MOSCOW_CREDENTIALS_H
#define MOSCOW_CREDENTIALS_H
#include <cpuid.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>

#define ROUNDS 310000

struct config {
    char user[65];
    unsigned char salt[16], digest[32];
    unsigned port;
};

/* Moscow's getrandom uses timing alone. Seed OpenSSL from the CPU as
 * Kaliningrad does before generating session keys. */
static int seed_random(void)
{
    unsigned eax, ebx, ecx, edx;
    unsigned long seed[8];
    if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx) || !(ecx & bit_RDRND))
        return -1;
    for (size_t i = 0; i < sizeof seed / sizeof seed[0]; ++i) {
        unsigned char ready = 0;
        for (int attempt = 0; attempt < 10 && !ready; ++attempt)
            __asm__ volatile("rdrand %0; setc %1" : "=r"(seed[i]), "=qm"(ready));
        if (!ready) {
            OPENSSL_cleanse(seed, sizeof seed);
            return -1;
        }
    }
    RAND_seed(seed, sizeof seed);
    OPENSSL_cleanse(seed, sizeof seed);
    return RAND_status() == 1 ? 0 : -1;
}

static int unhex(unsigned char *out, const char *raw, size_t size)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        const char *a = strchr(digits, raw[2*i]);
        const char *b = strchr(digits, raw[2*i+1]);
        if (!a || !b || !*a || !*b) return -1;
        out[i] = (unsigned char)((a-digits)*16 + (b-digits));
    }
    return 0;
}

static int config_load(struct config *cfg, const char *filename)
{
    FILE *file = fopen(filename, "r");
    if (!file) return -1;
    char salt[33], digest[65], trailing;
    int fields = fscanf(file, "%64s %5u %32s %64s %c",
                        cfg->user, &cfg->port, salt, digest, &trailing);
    fclose(file);
    return fields == 4 && cfg->port > 0 && cfg->port < 65536 &&
           strlen(salt) == 32 && strlen(digest) == 64 &&
           unhex(cfg->salt, salt, sizeof cfg->salt) == 0 &&
           unhex(cfg->digest, digest, sizeof cfg->digest) == 0 ? 0 : -1;
}

static int password_ok(const struct config *cfg, const char *user, const char *password)
{
    if (!user || !password || strlen(password) > 1024) return 0;
    unsigned char got[32];
    int ok = PKCS5_PBKDF2_HMAC(password, (int)strlen(password), cfg->salt,
                               (int)sizeof cfg->salt, ROUNDS, EVP_sha256(),
                               (int)sizeof got, got) == 1 &&
             CRYPTO_memcmp(got, cfg->digest, sizeof got) == 0 &&
             strcmp(user, cfg->user) == 0;
    OPENSSL_cleanse(got, sizeof got);
    return ok;
}

#endif
