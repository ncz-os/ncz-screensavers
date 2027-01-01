/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_update_manifest.h"

#include <stdlib.h>
#include <string.h>

#include "third_party/tweetnacl/tweetnacl.h"

#define MANIFEST_MAX 4096
#define SIZE_MAX_BYTES (600ul * 1024 * 1024)

/* TweetNaCl asks for this to make keys, which is never done here. */
void randombytes(unsigned char *out, unsigned long long n)
{
    (void)out;
    (void)n;
    abort();
}

int bh_version_newer(const char *a, const char *b)
{
    while (*a || *b) {
        char *na, *nb;
        const unsigned long va = strtoul(a, &na, 10), vb = strtoul(b, &nb, 10);
        if (va != vb) return va > vb;
        a = *na == '.' ? na + 1 : "";
        b = *nb == '.' ? nb + 1 : "";
    }
    return 0;
}

/* Exactly n bytes from base64 text of the given length, or 0. */
static int unbase64(const char *in, size_t length, unsigned char *out, size_t n)
{
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned long bits = 0;
    int held = 0;
    size_t at = 0;
    while (length && (in[length - 1] == '=' || in[length - 1] == '\r' || in[length - 1] == '\n')) --length;
    for (size_t i = 0; i < length; ++i) {
        const char *p = in[i] ? strchr(abc, in[i]) : NULL;
        if (!p) return 0;
        bits = ((bits << 6) | (unsigned long)(p - abc)) & 0xffffffu;
        held += 6;
        if (held >= 8) {
            held -= 8;
            if (at >= n) return 0;
            out[at++] = (unsigned char)(bits >> held);
        }
    }
    return at == n;
}

/* The value of "key=" on a line of its own; 0 when absent or too long. */
static int field(const char *text, const char *key, char *out, size_t size)
{
    const size_t k = strlen(key);
    for (const char *line = text; line && *line;) {
        const char *end = strchr(line, '\n');
        const size_t n = end ? (size_t)(end - line) : strlen(line);
        if (n > k && !strncmp(line, key, k) && line[k] == '=') {
            size_t v = n - k - 1;
            if (v && line[k + v] == '\r') --v;
            if (!v || v >= size) return 0;
            memcpy(out, line + k + 1, v);
            out[v] = 0;
            return 1;
        }
        line = end ? end + 1 : NULL;
    }
    return 0;
}

BhUpdate bh_update_read(const char *text, size_t length, const char *public_key, const char *channel,
                        const char *feed_url, const char *have, BhManifest *out)
{
    static const char head[] = "bh-update 1\n";
    memset(out, 0, sizeof *out);
    if (!text || length < sizeof head || length > MANIFEST_MAX || memchr(text, 0, length)) return BH_UPDATE_BAD;
    char body[MANIFEST_MAX + 1];
    memcpy(body, text, length);
    body[length] = 0;
    if (strncmp(body, head, sizeof head - 1)) return BH_UPDATE_BAD;

    /* The last line signs every byte before it. */
    char *sig = strstr(body, "\nsig=");
    if (!sig) return BH_UPDATE_BAD;
    ++sig;
    const size_t signed_length = (size_t)(sig - body);
    unsigned char key[32], signed_message[64 + MANIFEST_MAX], opened[64 + MANIFEST_MAX];
    unsigned long long opened_length = 0;
    if (!unbase64(public_key, strlen(public_key), key, sizeof key) ||
        !unbase64(sig + 4, strlen(sig + 4), signed_message, 64))
        return BH_UPDATE_BAD;
    memcpy(signed_message + 64, body, signed_length);
    if (crypto_sign_ed25519_tweet_open(opened, &opened_length, signed_message, 64 + signed_length, key) != 0)
        return BH_UPDATE_BAD;
    *sig = 0; /* nothing below the signed part is read */

    char wanted[32], size[16];
    if (!field(body, "channel", wanted, sizeof wanted) || strcmp(wanted, channel)) return BH_UPDATE_BAD;
    if (!field(body, "version", out->version, sizeof out->version) ||
        !field(body, "url", out->url, sizeof out->url) || !field(body, "size", size, sizeof size) ||
        !field(body, "sha256", out->sha256, sizeof out->sha256))
        return BH_UPDATE_BAD;
    if (strspn(out->version, "0123456789.") != strlen(out->version)) return BH_UPDATE_BAD;
    if (strlen(out->sha256) != 64 || strspn(out->sha256, "0123456789abcdef") != 64) return BH_UPDATE_BAD;
    if (strspn(size, "0123456789") != strlen(size)) return BH_UPDATE_BAD;
    out->size = strtoul(size, NULL, 10);
    if (!out->size || out->size > SIZE_MAX_BYTES) return BH_UPDATE_BAD;

    const char *slash = strrchr(feed_url, '/');
    const size_t folder = slash ? (size_t)(slash - feed_url) + 1 : 0;
    if (folder < 9 || strncmp(out->url, feed_url, folder)) return BH_UPDATE_BAD;
    const char *name = out->url + folder;
    if (!*name || strchr(name, '/') || strchr(name, '\\') || strchr(name, '%') || strchr(name, '?'))
        return BH_UPDATE_BAD;

    return bh_version_newer(out->version, have) ? BH_UPDATE_OFFERED : BH_UPDATE_CURRENT;
}
