// Platform-independent helpers for the manual update check:
// version comparison, SHA-256, ZIP entry extraction (stored and
// deflate) and small JSON/text lookups for the GitHub release reply.
// Kept free of Windows calls so the logic can be unit-tested anywhere.
#pragma once
#include <stddef.h>
#ifndef NOCRT
#include <string.h>
#endif
// With NOCRT, the string functions are declared by minilib.h, which
// main.c includes before this header.

// ---- Versions -------------------------------------------------------
// Accepts "1.3", "V1.3", "v1.3.0" and ignores any suffix after the
// numeric components. Returns the number of components parsed.
static int version_parse(const char *s, int out[4]) {
    out[0] = out[1] = out[2] = out[3] = 0;
    if (!s) return 0;
    while (*s == ' ' || *s == 'v' || *s == 'V') s++;
    int n = 0;
    while (n < 4 && *s >= '0' && *s <= '9') {
        int v = 0;
        while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
        out[n++] = v;
        if (*s == '.') s++; else break;
    }
    return n;
}
static int version_compare(const char *a, const char *b) {
    int va[4], vb[4];
    if (!version_parse(a, va) || !version_parse(b, vb)) return 0;
    for (int i = 0; i < 4; i++)
        if (va[i] != vb[i]) return va[i] < vb[i] ? -1 : 1;
    return 0;
}

// ---- SHA-256 --------------------------------------------------------
typedef struct {
    unsigned int state[8];
    unsigned long long bitlen;
    unsigned char data[64];
    unsigned int datalen;
} Sha256;
#define SHA256_ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static const unsigned int SHA256_K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};
static void sha256_transform(Sha256 *ctx, const unsigned char data[]) {
    unsigned int m[64];
    for (int i = 0, j = 0; i < 16; i++, j += 4)
        m[i] = ((unsigned int)data[j] << 24) | ((unsigned int)data[j + 1] << 16) |
               ((unsigned int)data[j + 2] << 8) | (unsigned int)data[j + 3];
    for (int i = 16; i < 64; i++) {
        unsigned int s0 = SHA256_ROTR(m[i - 15], 7) ^ SHA256_ROTR(m[i - 15], 18) ^ (m[i - 15] >> 3);
        unsigned int s1 = SHA256_ROTR(m[i - 2], 17) ^ SHA256_ROTR(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }
    unsigned int a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    unsigned int e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        unsigned int S1 = SHA256_ROTR(e, 6) ^ SHA256_ROTR(e, 11) ^ SHA256_ROTR(e, 25);
        unsigned int ch = (e & f) ^ (~e & g);
        unsigned int t1 = h + S1 + ch + SHA256_K[i] + m[i];
        unsigned int S0 = SHA256_ROTR(a, 2) ^ SHA256_ROTR(a, 13) ^ SHA256_ROTR(a, 22);
        unsigned int maj = (a & b) ^ (a & c) ^ (b & c);
        unsigned int t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}
static void sha256_init(Sha256 *ctx) {
    ctx->datalen = 0; ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
}
static void sha256_update(Sha256 *ctx, const unsigned char data[], size_t len) {
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen] = data[i];
        ctx->datalen++;
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}
static void sha256_final(Sha256 *ctx, unsigned char hash[32]) {
    unsigned int i = ctx->datalen;
    if (ctx->datalen < 56) {
        ctx->data[i++] = 0x80;
        while (i < 56) ctx->data[i++] = 0x00;
    } else {
        ctx->data[i++] = 0x80;
        while (i < 64) ctx->data[i++] = 0x00;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }
    ctx->bitlen += ctx->datalen * 8;
    ctx->data[63] = (unsigned char)ctx->bitlen;
    ctx->data[62] = (unsigned char)(ctx->bitlen >> 8);
    ctx->data[61] = (unsigned char)(ctx->bitlen >> 16);
    ctx->data[60] = (unsigned char)(ctx->bitlen >> 24);
    ctx->data[59] = (unsigned char)(ctx->bitlen >> 32);
    ctx->data[58] = (unsigned char)(ctx->bitlen >> 40);
    ctx->data[57] = (unsigned char)(ctx->bitlen >> 48);
    ctx->data[56] = (unsigned char)(ctx->bitlen >> 56);
    sha256_transform(ctx, ctx->data);
    for (i = 0; i < 4; i++)
        for (unsigned int j = 0; j < 8; j++)
            hash[i + (j * 4)] = (unsigned char)((ctx->state[j] >> (24 - i * 8)) & 0xff);
}
static void sha256_hex(const unsigned char *data, size_t len, char out[65]) {
    Sha256 ctx; unsigned char hash[32];
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, hash);
    static const char *hex = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hex[hash[i] >> 4];
        out[i * 2 + 1] = hex[hash[i] & 15];
    }
    out[64] = 0;
}
static int hex_equal_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    for (int i = 0; i < 64; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (!x || x != y) return 0;
    }
    return 1;
}
// Find the SHA-256 published for `filename` in a SHA256SUMS text
// ("<hash>  <name>" per line). Returns 1 and fills out[65] on success.
static int sha256sums_lookup(const char *text, const char *filename, char out[65]) {
    if (!text || !filename) return 0;
    size_t flen = strlen(filename);
    const char *p = text;
    while (*p) {
        const char *line_end = strchr(p, '\n');
        size_t llen = line_end ? (size_t)(line_end - p) : strlen(p);
        if (llen >= 64 + flen) {
            int is_hex = 1;
            for (int i = 0; i < 64; i++) {
                char c = p[i];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                      (c >= 'A' && c <= 'F'))) { is_hex = 0; break; }
            }
            if (is_hex) {
                // The name may carry a folder prefix or a '*' marker.
                for (size_t i = 64; i + flen <= llen; i++) {
                    if (!memcmp(p + i, filename, flen) &&
                        (i == 64 || p[i - 1] == ' ' || p[i - 1] == '*' ||
                         p[i - 1] == '/' || p[i - 1] == '\\')) {
                        memcpy(out, p, 64);
                        out[64] = 0;
                        return 1;
                    }
                }
            }
        }
        if (!line_end) break;
        p = line_end + 1;
    }
    return 0;
}

// ---- Minimal JSON string lookup -------------------------------------
// Find `"key": "value"` between begin and end (end may be NULL for the
// whole string). Handles the escapes GitHub emits in URLs.
static int json_get_string(const char *begin, const char *end,
                           const char *key, char *out, size_t cap) {
    if (!begin || !key || cap == 0) return 0;
    char pat[96];
    size_t kl = strlen(key);
    if (kl + 4 >= sizeof(pat)) return 0;
    pat[0] = '"'; memcpy(pat + 1, key, kl);
    pat[kl + 1] = '"'; pat[kl + 2] = ':'; pat[kl + 3] = 0;
    const char *p = begin;
    while ((p = strstr(p, pat)) != NULL) {
        if (end && p >= end) return 0;
        const char *v = p + kl + 3;
        while (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n') v++;
        if (*v != '"') { p += kl + 3; continue; }
        v++;
        size_t o = 0;
        while (*v && *v != '"') {
            char c = *v++;
            if (c == '\\' && *v) {
                char e = *v++;
                if (e == 'n') c = '\n';
                else if (e == 't') c = '\t';
                else if (e == 'r') c = '\r';
                else if (e == 'u') {
                    // Only ASCII \u00XX is decoded; anything else
                    // becomes '?' (asset names and URLs are ASCII).
                    int code = 0, ok = 1;
                    for (int i = 0; i < 4; i++) {
                        char h = v[i];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code += h - '0';
                        else if (h >= 'a' && h <= 'f') code += h - 'a' + 10;
                        else if (h >= 'A' && h <= 'F') code += h - 'A' + 10;
                        else { ok = 0; break; }
                    }
                    if (ok) v += 4;
                    c = (ok && code > 0 && code < 128) ? (char)code : '?';
                } else c = e; // \/ \\ \" and friends
            }
            if (o + 1 < cap) out[o++] = c;
        }
        out[o] = 0;
        return o > 0;
    }
    return 0;
}

// ---- ZIP extraction -------------------------------------------------
// Inflate (RFC 1951) for the single entry we need, plus central
// directory parsing. No ZIP64: release archives are a few megabytes.
typedef struct {
    const unsigned char *next;
    size_t left;
    unsigned int bitbuf;
    int bitcnt;
} InflateIn;
static int inflate_bits(InflateIn *in, int need) {
    while (in->bitcnt < need) {
        if (in->left == 0) return -1;
        in->bitbuf |= (unsigned int)(*in->next++) << in->bitcnt;
        in->left--;
        in->bitcnt += 8;
    }
    int val = (int)(in->bitbuf & ((1u << need) - 1u));
    in->bitbuf >>= need;
    in->bitcnt -= need;
    return val;
}
typedef struct {
    unsigned short counts[16];
    unsigned short symbols[288];
} Huffman;
static int huffman_build(Huffman *h, const unsigned char *lengths, int n) {
    memset(h->counts, 0, sizeof(h->counts));
    for (int i = 0; i < n; i++) h->counts[lengths[i]]++;
    if (h->counts[0] == n) return -1;
    int left = 1;
    for (int len = 1; len < 16; len++) {
        left <<= 1;
        left -= h->counts[len];
        if (left < 0) return -1;
    }
    unsigned short offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; len++)
        offs[len + 1] = (unsigned short)(offs[len] + h->counts[len]);
    for (int i = 0; i < n; i++)
        if (lengths[i]) h->symbols[offs[lengths[i]]++] = (unsigned short)i;
    return 0;
}
static int huffman_decode(InflateIn *in, const Huffman *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        int bit = inflate_bits(in, 1);
        if (bit < 0) return -1;
        code |= bit;
        int count = h->counts[len];
        if (code - first < count) return h->symbols[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}
static const unsigned short INFLATE_LEN_BASE[29] = {
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
};
static const unsigned char INFLATE_LEN_EXTRA[29] = {
    0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
};
static const unsigned short INFLATE_DIST_BASE[30] = {
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
    1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
};
static const unsigned char INFLATE_DIST_EXTRA[30] = {
    0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
};
// Decompress a raw deflate stream. Returns the output length, or -1.
static long inflate_raw(const unsigned char *in_data, size_t in_len,
                        unsigned char *out, size_t out_cap) {
    InflateIn in;
    in.next = in_data; in.left = in_len; in.bitbuf = 0; in.bitcnt = 0;
    size_t out_len = 0;
    for (;;) {
        int bfinal = inflate_bits(&in, 1);
        int btype = inflate_bits(&in, 2);
        if (bfinal < 0 || btype < 0) return -1;
        if (btype == 0) {
            in.bitbuf = 0; in.bitcnt = 0;
            if (in.left < 4) return -1;
            unsigned int len = in.next[0] | ((unsigned int)in.next[1] << 8);
            unsigned int nlen = in.next[2] | ((unsigned int)in.next[3] << 8);
            in.next += 4; in.left -= 4;
            if (len != (nlen ^ 0xffffu) || in.left < len) return -1;
            if (out_len + len > out_cap) return -1;
            memcpy(out + out_len, in.next, len);
            in.next += len; in.left -= len; out_len += len;
        } else if (btype == 1 || btype == 2) {
            unsigned char lit_lengths[288], dist_lengths[32];
            if (btype == 1) {
                for (int i = 0; i < 144; i++) lit_lengths[i] = 8;
                for (int i = 144; i < 256; i++) lit_lengths[i] = 9;
                for (int i = 256; i < 280; i++) lit_lengths[i] = 7;
                for (int i = 280; i < 288; i++) lit_lengths[i] = 8;
                for (int i = 0; i < 32; i++) dist_lengths[i] = 5;
            } else {
                int hlit = inflate_bits(&in, 5);
                int hdist = inflate_bits(&in, 5);
                int hclen = inflate_bits(&in, 4);
                if (hlit < 0 || hdist < 0 || hclen < 0) return -1;
                hlit += 257; hdist += 1; hclen += 4;
                if (hlit > 288 || hdist > 32) return -1;
                static const unsigned char order[19] = {
                    16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
                };
                unsigned char code_lengths[19];
                memset(code_lengths, 0, sizeof(code_lengths));
                for (int i = 0; i < hclen; i++) {
                    int v = inflate_bits(&in, 3);
                    if (v < 0) return -1;
                    code_lengths[order[i]] = (unsigned char)v;
                }
                Huffman code_huff;
                if (huffman_build(&code_huff, code_lengths, 19) != 0) return -1;
                unsigned char lengths[288 + 32];
                int total = hlit + hdist, i = 0;
                while (i < total) {
                    int sym = huffman_decode(&in, &code_huff);
                    if (sym < 0) return -1;
                    if (sym < 16) {
                        lengths[i++] = (unsigned char)sym;
                    } else if (sym == 16) {
                        if (i == 0) return -1;
                        int prev = lengths[i - 1];
                        int rep = inflate_bits(&in, 2);
                        if (rep < 0) return -1;
                        rep += 3;
                        if (i + rep > total) return -1;
                        while (rep-- > 0) lengths[i++] = (unsigned char)prev;
                    } else if (sym == 17 || sym == 18) {
                        int rep = inflate_bits(&in, sym == 17 ? 3 : 7);
                        if (rep < 0) return -1;
                        rep += sym == 17 ? 3 : 11;
                        if (i + rep > total) return -1;
                        while (rep-- > 0) lengths[i++] = 0;
                    } else return -1;
                }
                memcpy(lit_lengths, lengths, (size_t)hlit);
                for (int j = hlit; j < 288; j++) lit_lengths[j] = 0;
                memcpy(dist_lengths, lengths + hlit, (size_t)hdist);
                for (int j = hdist; j < 32; j++) dist_lengths[j] = 0;
            }
            Huffman lit_huff, dist_huff;
            if (huffman_build(&lit_huff, lit_lengths, 288) != 0) return -1;
            if (huffman_build(&dist_huff, dist_lengths, 32) != 0) return -1;
            for (;;) {
                int sym = huffman_decode(&in, &lit_huff);
                if (sym < 0) return -1;
                if (sym < 256) {
                    if (out_len >= out_cap) return -1;
                    out[out_len++] = (unsigned char)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li >= 29) return -1;
                    int length = INFLATE_LEN_BASE[li];
                    if (INFLATE_LEN_EXTRA[li]) {
                        int extra = inflate_bits(&in, INFLATE_LEN_EXTRA[li]);
                        if (extra < 0) return -1;
                        length += extra;
                    }
                    int dsym = huffman_decode(&in, &dist_huff);
                    if (dsym < 0 || dsym >= 30) return -1;
                    int dist = INFLATE_DIST_BASE[dsym];
                    if (INFLATE_DIST_EXTRA[dsym]) {
                        int extra = inflate_bits(&in, INFLATE_DIST_EXTRA[dsym]);
                        if (extra < 0) return -1;
                        dist += extra;
                    }
                    if ((size_t)dist > out_len) return -1;
                    if (out_len + (size_t)length > out_cap) return -1;
                    for (int k = 0; k < length; k++) {
                        out[out_len] = out[out_len - (size_t)dist];
                        out_len++;
                    }
                }
            }
        } else return -1;
        if (bfinal) break;
    }
    return (long)out_len;
}
static unsigned int zip_u32(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}
static unsigned int zip_u16(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}
// Extract the entry whose file name (last path component) matches
// `basename`, case-insensitively. The caller provides the output
// buffer; returns the extracted length, or -1.
static long zip_extract_basename(const unsigned char *zip, size_t zip_len,
                                 const char *basename,
                                 unsigned char *out, size_t out_cap) {
    if (zip_len < 22 || !basename) return -1;
    // Locate the end-of-central-directory record.
    size_t eocd = (size_t)-1;
    size_t scan = zip_len > 65557 ? zip_len - 65557 : 0;
    for (size_t i = zip_len - 22 + 1; i-- > scan;) {
        if (zip_u32(zip + i) == 0x06054b50u &&
            i + 22 + zip_u16(zip + i + 20) == zip_len) { eocd = i; break; }
    }
    if (eocd == (size_t)-1) return -1;
    unsigned int entries = zip_u16(zip + eocd + 10);
    size_t cd = zip_u32(zip + eocd + 16);
    size_t blen = strlen(basename);
    for (unsigned int e = 0; e < entries; e++) {
        if (cd + 46 > zip_len || zip_u32(zip + cd) != 0x02014b50u) return -1;
        unsigned int method = zip_u16(zip + cd + 10);
        unsigned int comp_size = zip_u32(zip + cd + 20);
        unsigned int uncomp_size = zip_u32(zip + cd + 24);
        unsigned int name_len = zip_u16(zip + cd + 28);
        unsigned int extra_len = zip_u16(zip + cd + 30);
        unsigned int comment_len = zip_u16(zip + cd + 32);
        unsigned int local_off = zip_u32(zip + cd + 42);
        if (cd + 46 + name_len > zip_len) return -1;
        const unsigned char *name = zip + cd + 46;
        // Last path component of the entry name.
        size_t start = 0;
        for (unsigned int i = 0; i < name_len; i++)
            if (name[i] == '/' || name[i] == '\\') start = i + 1;
        int match = name_len - start == blen;
        if (match) {
            for (size_t i = 0; i < blen; i++) {
                char a = (char)name[start + i], b = basename[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
                if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
                if (a != b) { match = 0; break; }
            }
        }
        if (match) {
            if (uncomp_size == 0 || uncomp_size > out_cap) return -1;
            if (local_off + 30 > zip_len ||
                zip_u32(zip + local_off) != 0x04034b50u) return -1;
            unsigned int lname = zip_u16(zip + local_off + 26);
            unsigned int lextra = zip_u16(zip + local_off + 28);
            size_t data_off = (size_t)local_off + 30 + lname + lextra;
            if (data_off + comp_size > zip_len) return -1;
            if (method == 0) {
                if (comp_size != uncomp_size) return -1;
                memcpy(out, zip + data_off, comp_size);
                return (long)comp_size;
            }
            if (method == 8) {
                long got = inflate_raw(zip + data_off, comp_size, out, out_cap);
                return got == (long)uncomp_size ? got : -1;
            }
            return -1;
        }
        cd += 46 + name_len + extra_len + comment_len;
    }
    return -1;
}
