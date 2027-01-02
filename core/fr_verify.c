/* See fr_verify.h. The Ed25519 arithmetic follows TweetNaCl (public domain: D. J. Bernstein, B. van Gastel, W. Janssen,
   T. Lange, P. Schwabe, S. Smetsers), only the part that checks a signature. Nothing here is secret, so nothing has to
   run in constant time. */
#include "fr_verify.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The public half of the update key; tools/version_json.py refuses to sign with any other key. */
static const unsigned char kUpdateKey[32] = {
    0xcf, 0xc2, 0xa6, 0xff, 0xf5, 0x33, 0xb3, 0x97, 0x00, 0xb7, 0xed, 0x65, 0x87, 0x94, 0x04, 0xc3,
    0x72, 0x86, 0x38, 0x45, 0xe3, 0x08, 0xe4, 0x62, 0x4e, 0x60, 0xdc, 0x68, 0xc8, 0x5c, 0xda, 0x67};

typedef int64_t gf[16];
static const gf kZero = {0}, kOne = {1};
static const gf D = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070, 0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
static const gf D2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
static const gf BX = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
static const gf BY = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};
static const gf SQRTM1 = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43, 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};

/* ---------------------------------------------------------------- SHA-512 */
static const uint64_t K[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL, 0x3956c25bf348b538ULL,
    0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL, 0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
    0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL, 0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL,
    0xc19bf174cf692694ULL, 0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL, 0x983e5152ee66dfabULL,
    0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL, 0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
    0x06ca6351e003826fULL, 0x142929670a0e6e70ULL, 0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL,
    0x53380d139d95b3dfULL, 0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL, 0xd192e819d6ef5218ULL,
    0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL, 0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
    0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL, 0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL,
    0x682e6ff3d6b2b8a3ULL, 0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL, 0xca273eceea26619cULL,
    0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL, 0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
    0x113f9804bef90daeULL, 0x1b710b35131c471bULL, 0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL,
    0x431d67c49c100d4cULL, 0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL};

static uint64_t rotr(uint64_t x, int c) { return (x >> c) | (x << (64 - c)); }

typedef struct {
    uint64_t h[8], total;
    unsigned char buf[128];
    size_t used;
} sha512;

static void sha_block(sha512 *s, const unsigned char *p)
{
    uint64_t w[80], v[8];
    for (int i = 0; i < 16; i++) {
        w[i] = 0;
        for (int j = 0; j < 8; j++) w[i] = w[i] << 8 | p[8 * i + j];
    }
    for (int i = 16; i < 80; i++) {
        uint64_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + w[i - 7] + (rotr(a, 1) ^ rotr(a, 8) ^ (a >> 7)) + (rotr(b, 19) ^ rotr(b, 61) ^ (b >> 6));
    }
    memcpy(v, s->h, sizeof v);
    for (int i = 0; i < 80; i++) {
        uint64_t t1 = v[7] + (rotr(v[4], 14) ^ rotr(v[4], 18) ^ rotr(v[4], 41)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) +
                      K[i] + w[i];
        uint64_t t2 = (rotr(v[0], 28) ^ rotr(v[0], 34) ^ rotr(v[0], 39)) +
                      ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}

static void sha_init(sha512 *s)
{
    static const uint64_t h[8] = {
        0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL};
    memset(s, 0, sizeof *s);
    memcpy(s->h, h, sizeof h);
}

static void sha_add(sha512 *s, const unsigned char *p, size_t n)
{
    s->total += n;
    while (n--) {
        s->buf[s->used++] = *p++;
        if (s->used == sizeof s->buf) {
            sha_block(s, s->buf);
            s->used = 0;
        }
    }
}

static void sha_end(sha512 *s, unsigned char out[64])
{
    uint64_t bits = s->total * 8;
    unsigned char b = 0x80, len[8];
    sha_add(s, &b, 1);
    b = 0;
    while (s->used != 120) sha_add(s, &b, 1);
    for (int i = 0; i < 8; i++) len[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_add(s, len, 8);
    for (int i = 0; i < 64; i++) out[i] = (unsigned char)(s->h[i / 8] >> (56 - 8 * (i % 8)));
}

/* ---------------------------------------------------------------- numbers modulo 2^255 - 19 */
static void copy(gf r, const gf a) { memcpy(r, a, sizeof(gf)); }

static void carry(gf o)
{
    for (int i = 0; i < 16; i++) {
        o[i] += 65536;
        int64_t c = o[i] >> 16;
        if (i < 15) o[i + 1] += c - 1;
        else o[0] += 38 * (c - 1);
        o[i] -= c * 65536;
    }
}

static void swap_if(gf p, gf q, int b)
{
    if (!b) return;
    gf t;
    copy(t, p);
    copy(p, q);
    copy(q, t);
}

static void pack(unsigned char out[32], const gf n)
{
    gf m, t;
    copy(t, n);
    carry(t);
    carry(t);
    carry(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int negative = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        swap_if(t, m, !negative);
    }
    for (int i = 0; i < 16; i++) {
        out[2 * i] = (unsigned char)(t[i] & 0xff);
        out[2 * i + 1] = (unsigned char)((t[i] >> 8) & 0xff);
    }
}

static int differ(const gf a, const gf b)
{
    unsigned char c[32], d[32];
    pack(c, a);
    pack(d, b);
    return memcmp(c, d, 32) != 0;
}

static int parity(const gf a)
{
    unsigned char d[32];
    pack(d, a);
    return d[0] & 1;
}

static void add(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void sub(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }

static void mul(gf o, const gf a, const gf b)
{
    int64_t t[31] = {0};
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    memcpy(o, t, sizeof(gf));
    carry(o);
    carry(o);
}

/* a^(2^255 - 21) = 1/a, and a^(2^252 - 3) for the square root: every bit of the exponent is 1 except the skipped ones */
static void power(gf o, const gf a, int top, int skip1, int skip2)
{
    gf c;
    copy(c, a);
    for (int i = top; i >= 0; i--) {
        mul(c, c, c);
        if (i != skip1 && i != skip2) mul(c, c, a);
    }
    copy(o, c);
}

/* ---------------------------------------------------------------- points of the curve */
static void point_add(gf p[4], gf q[4])
{
    gf a, b, c, d, t, e, f, g, h;
    sub(a, p[1], p[0]);
    sub(t, q[1], q[0]);
    mul(a, a, t);
    add(b, p[0], p[1]);
    add(t, q[0], q[1]);
    mul(b, b, t);
    mul(c, p[3], q[3]);
    mul(c, c, D2);
    mul(d, p[2], q[2]);
    add(d, d, d);
    sub(e, b, a);
    sub(f, d, c);
    add(g, d, c);
    add(h, b, a);
    mul(p[0], e, f);
    mul(p[1], h, g);
    mul(p[2], g, f);
    mul(p[3], e, h);
}

static void point_mul(gf p[4], gf q[4], const unsigned char s[32])
{
    copy(p[0], kZero);
    copy(p[1], kOne);
    copy(p[2], kOne);
    copy(p[3], kZero);
    for (int i = 255; i >= 0; i--) {
        point_add(p, p);
        if ((s[i / 8] >> (i & 7)) & 1) point_add(p, q);
    }
}

static void point_pack(unsigned char r[32], gf p[4])
{
    gf tx, ty, zi;
    power(zi, p[2], 253, 2, 4);
    mul(tx, p[0], zi);
    mul(ty, p[1], zi);
    pack(r, ty);
    r[31] ^= (unsigned char)(parity(tx) << 7);
}

/* r = -(the point pk); 0 if pk is not on the curve */
static int unpack_negative(gf r[4], const unsigned char pk[32])
{
    gf t, chk, num, den, den2, den4, den6;
    copy(r[2], kOne);
    for (int i = 0; i < 16; i++) r[1][i] = pk[2 * i] + ((int64_t)pk[2 * i + 1] << 8);
    r[1][15] &= 0x7fff;
    mul(num, r[1], r[1]);
    mul(den, num, D);
    sub(num, num, r[2]);
    add(den, r[2], den);
    mul(den2, den, den);
    mul(den4, den2, den2);
    mul(den6, den4, den2);
    mul(t, den6, num);
    mul(t, t, den);
    power(t, t, 250, 1, -1);
    mul(t, t, num);
    mul(t, t, den);
    mul(t, t, den);
    mul(r[0], t, den);
    mul(chk, r[0], r[0]);
    mul(chk, chk, den);
    if (differ(chk, num)) mul(r[0], r[0], SQRTM1);
    mul(chk, r[0], r[0]);
    mul(chk, chk, den);
    if (differ(chk, num)) return 0;
    if (parity(r[0]) == (pk[31] >> 7)) sub(r[0], kZero, r[0]);
    mul(r[3], r[0], r[1]);
    return 1;
}

static const unsigned char L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                                    0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                                    0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

/* out = the 512-bit number in h modulo L, bit by bit */
static void reduce(unsigned char out[32], const unsigned char h[64])
{
    unsigned char r[32] = {0};
    for (int bit = 511; bit >= 0; bit--) {
        int c = (h[bit / 8] >> (bit & 7)) & 1, borrow = 0;
        unsigned char t[32];
        for (int i = 0; i < 32; i++) {
            int v = r[i] * 2 + c;
            r[i] = (unsigned char)v;
            c = v >> 8;
        }
        for (int i = 0; i < 32; i++) {
            int v = r[i] - L[i] - borrow;
            t[i] = (unsigned char)v;
            borrow = v < 0;
        }
        if (!borrow) memcpy(r, t, 32);
    }
    memcpy(out, r, 32);
}

int fr_ed25519_verify(const unsigned char sig[64], const unsigned char *msg, size_t n, const unsigned char pk[32])
{
    gf p[4], q[4], b[4];
    unsigned char h[64], k[32], t[32];
    int below = 0;
    for (int i = 31; i >= 0 && !below; i--) { /* the number S must be less than L */
        if (sig[32 + i] > L[i]) return 0;
        below = sig[32 + i] < L[i];
    }
    if (!below || !unpack_negative(q, pk)) return 0;
    sha512 s;
    sha_init(&s);
    sha_add(&s, sig, 32);
    sha_add(&s, pk, 32);
    sha_add(&s, msg, n);
    sha_end(&s, h);
    reduce(k, h);
    point_mul(p, q, k);
    copy(b[0], BX);
    copy(b[1], BY);
    copy(b[2], kOne);
    mul(b[3], BX, BY);
    point_mul(q, b, sig + 32);
    point_add(p, q);
    point_pack(t, p);
    return memcmp(t, sig, 32) == 0;
}

int fr_update_signed(const char *version, const char *file, const char *sha256, const char *sig_hex)
{
    char msg[256];
    unsigned char sig[64];
    if (!version || !file || !sha256 || !sig_hex || strlen(sig_hex) != 128 || strlen(sha256) != 64) return 0;
    for (int i = 0; i < 128; i++) {
        char c = sig_hex[i];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return 0;
        sig[i / 2] = (unsigned char)(i % 2 ? sig[i / 2] | v : v << 4);
    }
    int n = snprintf(msg, sizeof msg, "FastRevers update\n%s\n%s\n%s\n", version, file, sha256);
    if (n < 0 || n >= (int)sizeof msg) return 0;
    return fr_ed25519_verify(sig, (const unsigned char *)msg, (size_t)n, kUpdateKey);
}
