/* Checks the signature of an update (Ed25519). The private key is not on the website, on GitHub or in this repository:
   whoever breaks into them still cannot make FastRevers install a file of their own. */
#ifndef FR_VERIFY_H
#define FR_VERIFY_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* 1 if sig_hex (128 hex digits) signs exactly this version, file name and SHA-256 (lowercase hex) with the update key. */
int fr_update_signed(const char *version, const char *file, const char *sha256, const char *sig_hex);
/* Plain Ed25519 (RFC 8032): 1 if the signature is right. */
int fr_ed25519_verify(const unsigned char sig[64], const unsigned char *msg, size_t n, const unsigned char pk[32]);
#ifdef __cplusplus
}
#endif
#endif
