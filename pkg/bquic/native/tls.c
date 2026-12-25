/*
 * OpenSSL's TLS 1.3 for QUIC (RFC 9001): handshake messages go in and come out bare, and secrets come out for each
 * stage. No packet, no socket and no clock here.
 *
 * What a step brings forth waits in one queue, in the order OpenSSL made it, as records:
 *   kind (1 byte), level (1 byte), length (4 bytes, little endian), data
 */
#include <openssl/core_dispatch.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { MESSAGE = 1, READ_SECRET = 2, WRITE_SECRET = 3, PARAMS = 4, ALERT = 5, TROUBLE = 6 };

/* What a context needs beside OpenSSL's own. It goes when OpenSSL frees the context, which every session keeps alive. */
struct extra {
    uint8_t peer[32];
    int has_peer;
    size_t alpn_len;
    uint8_t alpn[];
};

struct piece {
    struct piece *next;
    size_t len, at;
    uint8_t data[];
};

struct tls {
    SSL *ssl;
    uint8_t *params;
    struct piece *first, *last; /* what came in and OpenSSL has not taken */
    uint8_t *out;
    size_t out_len, out_cap;
    uint8_t write_level;
    int done;
};

static int extra_index = -1;
static pthread_once_t once = PTHREAD_ONCE_INIT;

static void extra_free(void *parent, void *ptr, CRYPTO_EX_DATA *ad, int idx, long argl, void *argp) {
    (void)parent; (void)ad; (void)idx; (void)argl; (void)argp;
    free(ptr);
}

static void make_index(void) { extra_index = SSL_CTX_get_ex_new_index(0, NULL, NULL, NULL, extra_free); }

static int choose_alpn(SSL *ssl, const uint8_t **out, uint8_t *out_len, const uint8_t *in, unsigned in_len, void *arg) {
    const struct extra *x = arg;
    (void)ssl;
    uint8_t *found = NULL;
    if (SSL_select_next_proto(&found, out_len, x->alpn, (unsigned)x->alpn_len, in, in_len) != OPENSSL_NPN_NEGOTIATED)
        return SSL_TLSEXT_ERR_ALERT_FATAL;
    *out = found;
    return SSL_TLSEXT_ERR_OK;
}

/* OpenSSL has checked that the peer holds the key. Here: is it one we want? */
static int check_raw_key(X509_STORE_CTX *store, void *arg) {
    const struct extra *x = arg;
    EVP_PKEY *peer = X509_STORE_CTX_get0_rpk(store);
    uint8_t key[32];
    size_t len = sizeof key;
    int fine = peer && EVP_PKEY_get_id(peer) == EVP_PKEY_ED25519 && EVP_PKEY_get_raw_public_key(peer, key, &len) == 1 &&
        len == sizeof key && (!x->has_peer || CRYPTO_memcmp(key, x->peer, sizeof key) == 0);
    X509_STORE_CTX_set_error(store, fine ? X509_V_OK : X509_V_ERR_RPK_UNTRUSTED);
    return fine;
}

void bquic_tls_ctx_free(void *ctx) { SSL_CTX_free(ctx); }

/* Raw Ed25519 keys on both sides (RFC 7250), always both proven. `peer`: the one key a client takes, 32 bytes; empty
 * for a server, which takes any and tells which. `alpn` is in TLS's wire form. */
void *bquic_tls_ctx_raw(uint32_t is_server, const uint8_t *seed, size_t seed_len, const uint8_t *peer, size_t peer_len,
                        const uint8_t *alpn, size_t alpn_len, const uint8_t *groups, size_t groups_len) {
    static const uint8_t rpk[] = {TLSEXT_cert_type_rpk};
    char names[256];
    ERR_clear_error();
    if (pthread_once(&once, make_index) != 0 || extra_index < 0 || seed_len != 32 || peer_len != (is_server ? 0 : 32) ||
        alpn_len == 0 || alpn_len > 65535 || groups_len >= sizeof names)
        return NULL;
    struct extra *x = calloc(1, sizeof *x + alpn_len);
    SSL_CTX *ctx = SSL_CTX_new(is_server ? TLS_server_method() : TLS_client_method());
    if (!x || !ctx || SSL_CTX_set_ex_data(ctx, extra_index, x) != 1) {
        free(x);
        SSL_CTX_free(ctx);
        return NULL;
    }
    memcpy(x->alpn, alpn, x->alpn_len = alpn_len);
    if (!is_server) memcpy(x->peer, peer, 32);
    x->has_peer = !is_server;
    if (groups_len) memcpy(names, groups, groups_len);
    names[groups_len] = 0;
    EVP_PKEY *key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, seed_len);
    int ok = key && SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION) == 1 &&
        SSL_CTX_set_max_proto_version(ctx, TLS1_3_VERSION) == 1 && SSL_CTX_use_PrivateKey(ctx, key) == 1 &&
        /* The quickest first. */
        SSL_CTX_set_ciphersuites(ctx, "TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256") == 1 &&
        SSL_CTX_set1_sigalgs_list(ctx, "ed25519") == 1 && SSL_CTX_set1_client_cert_type(ctx, rpk, sizeof rpk) == 1 &&
        SSL_CTX_set1_server_cert_type(ctx, rpk, sizeof rpk) == 1 &&
        (!groups_len || SSL_CTX_set1_groups_list(ctx, names) == 1) &&
        (is_server || SSL_CTX_set_alpn_protos(ctx, alpn, (unsigned)alpn_len) == 0);
    EVP_PKEY_free(key);
    if (!ok) {
        SSL_CTX_free(ctx);
        return NULL;
    }
    if (is_server) SSL_CTX_set_alpn_select_cb(ctx, choose_alpn, x);
    SSL_CTX_set_num_tickets(ctx, 0);
    SSL_CTX_set_session_cache_mode(ctx, SSL_SESS_CACHE_OFF);
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, NULL);
    SSL_CTX_set_cert_verify_callback(ctx, check_raw_key, x);
    return ctx;
}

/* Room for a record of `len` bytes behind its head, or NULL. */
static uint8_t *record(struct tls *t, uint8_t kind, uint8_t level, size_t len) {
    if (len > 1 << 20) return NULL;
    size_t need = t->out_len + 6 + len;
    if (need > t->out_cap) {
        size_t cap = need * 2;
        uint8_t *grown = malloc(cap);
        if (!grown) return NULL;
        if (t->out_len) memcpy(grown, t->out, t->out_len);
        /* Not realloc: there may be secrets in it. */
        OPENSSL_clear_free(t->out, t->out_cap);
        t->out = grown;
        t->out_cap = cap;
    }
    uint8_t *at = t->out + t->out_len;
    at[0] = kind;
    at[1] = level;
    for (int i = 0; i < 4; i++) at[2 + i] = (uint8_t)(len >> (8 * i));
    t->out_len = need;
    return at + 6;
}

static int on_send(SSL *s, const uint8_t *buf, size_t len, size_t *used, void *arg) {
    struct tls *t = arg;
    (void)s;
    uint8_t *at = record(t, MESSAGE, t->write_level, len);
    if (!at) return 0;
    if (len) memcpy(at, buf, len);
    *used = len;
    return 1;
}

static int on_receive(SSL *s, const uint8_t **buf, size_t *len, void *arg) {
    struct tls *t = arg;
    (void)s;
    *buf = t->first ? t->first->data + t->first->at : NULL;
    *len = t->first ? t->first->len - t->first->at : 0;
    return 1;
}

static int on_release(SSL *s, size_t len, void *arg) {
    struct tls *t = arg;
    (void)s;
    struct piece *p = t->first;
    if (!p) return len == 0;
    if (len > p->len - p->at) return 0;
    p->at += len;
    if (p->at == p->len) {
        t->first = p->next;
        if (!t->first) t->last = NULL;
        free(p);
    }
    return 1;
}

static int on_secret(SSL *s, uint32_t level, int writes, const uint8_t *secret, size_t len, void *arg) {
    struct tls *t = arg;
    const SSL_CIPHER *c = SSL_get_pending_cipher(s);
    if (!c) c = SSL_get_current_cipher(s);
    if (!c) return 0;
    uint8_t *at = record(t, writes ? WRITE_SECRET : READ_SECRET, (uint8_t)level, len + 2);
    if (!at) return 0;
    uint16_t id = SSL_CIPHER_get_protocol_id(c);
    at[0] = (uint8_t)(id >> 8);
    at[1] = (uint8_t)id;
    memcpy(at + 2, secret, len);
    if (writes) t->write_level = (uint8_t)level;
    return 1;
}

static int on_params(SSL *s, const uint8_t *params, size_t len, void *arg) {
    (void)s;
    uint8_t *at = record(arg, PARAMS, 0, len);
    if (at && len) memcpy(at, params, len);
    return at != NULL;
}

static int on_alert(SSL *s, uint8_t code, void *arg) {
    (void)s;
    uint8_t *at = record(arg, ALERT, 0, 1);
    if (at) *at = code;
    return at != NULL;
}

void bquic_tls_free(void *tls) {
    struct tls *t = tls;
    if (!t) return;
    SSL_free(t->ssl);
    while (t->first) {
        struct piece *next = t->first->next;
        free(t->first);
        t->first = next;
    }
    OPENSSL_clear_free(t->out, t->out_cap);
    free(t->params);
    free(t);
}

/* `params`: our transport parameters, encoded. */
void *bquic_tls_new(void *ctx, uint32_t is_server, const uint8_t *params, size_t params_len) {
    static const OSSL_DISPATCH calls[] = {
        {OSSL_FUNC_SSL_QUIC_TLS_CRYPTO_SEND, (void (*)(void))on_send},
        {OSSL_FUNC_SSL_QUIC_TLS_CRYPTO_RECV_RCD, (void (*)(void))on_receive},
        {OSSL_FUNC_SSL_QUIC_TLS_CRYPTO_RELEASE_RCD, (void (*)(void))on_release},
        {OSSL_FUNC_SSL_QUIC_TLS_YIELD_SECRET, (void (*)(void))on_secret},
        {OSSL_FUNC_SSL_QUIC_TLS_GOT_TRANSPORT_PARAMS, (void (*)(void))on_params},
        {OSSL_FUNC_SSL_QUIC_TLS_ALERT, (void (*)(void))on_alert},
        {0, NULL},
    };
    ERR_clear_error();
    struct tls *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    /* OpenSSL reads them later and keeps no copy. */
    t->params = malloc(params_len ? params_len : 1);
    t->ssl = SSL_new(ctx);
    if (!t->params || !t->ssl) goto fail;
    if (params_len) memcpy(t->params, params, params_len);
    if (SSL_set_quic_tls_cbs(t->ssl, calls, t) != 1 ||
        SSL_set_quic_tls_transport_params(t->ssl, t->params, params_len) != 1)
        goto fail;
    if (is_server) SSL_set_accept_state(t->ssl); else SSL_set_connect_state(t->ssl);
    return t;
fail:
    bquic_tls_free(t);
    return NULL;
}

/* Takes handshake bytes, in order and of the level OpenSSL reads at, and goes on as far as it can.
 * 0: more has to come, 1: the handshake is complete, -1: it failed, and the queue says why. */
int32_t bquic_tls_step(void *tls, const uint8_t *data, size_t len) {
    struct tls *t = tls;
    ERR_clear_error();
    if (len) {
        struct piece *p = malloc(sizeof *p + len);
        if (!p) return -1;
        p->next = NULL;
        p->len = len;
        p->at = 0;
        memcpy(p->data, data, len);
        if (t->last) t->last->next = p; else t->first = p;
        t->last = p;
    }
    int rc = 1;
    if (!t->done) {
        rc = SSL_do_handshake(t->ssl);
        t->done = rc == 1;
    }
    /* What comes after the handshake: tickets. Each read takes at least a piece or stops. */
    while (t->done && t->first) {
        const struct piece *p = t->first;
        size_t at = p->at;
        uint8_t none;
        rc = SSL_read(t->ssl, &none, 0);
        if (rc <= 0 && SSL_get_error(t->ssl, rc) != SSL_ERROR_WANT_READ) break;
        rc = 1;
        if (t->first == p && p->at == at) break;
    }
    if (rc == 1) return 1;
    if (SSL_get_error(t->ssl, rc) == SSL_ERROR_WANT_READ) return t->done;
    char why[256] = "TLS failed";
    unsigned long code = ERR_peek_error();
    if (code) ERR_error_string_n(code, why, sizeof why);
    uint8_t *at = record(t, TROUBLE, 0, strlen(why));
    if (at) memcpy(at, why, strlen(why));
    ERR_clear_error();
    return -1;
}

size_t bquic_tls_waiting(void *tls) { return ((struct tls *)tls)->out_len; }

/* Hands over the whole queue, if there is room for it, and forgets it. */
size_t bquic_tls_take(void *tls, uint8_t *out, size_t cap) {
    struct tls *t = tls;
    size_t len = t->out_len;
    if (len == 0 || cap < len) return 0;
    memcpy(out, t->out, len);
    OPENSSL_cleanse(t->out, len);
    t->out_len = 0;
    return len;
}

/* The protocol agreed on, at most 255 bytes; 0 when there is none. */
size_t bquic_tls_alpn(void *tls, uint8_t *out, size_t cap) {
    const uint8_t *name = NULL;
    unsigned len = 0;
    SSL_get0_alpn_selected(((struct tls *)tls)->ssl, &name, &len);
    if (!name || len > cap) return 0;
    memcpy(out, name, len);
    return len;
}

/* The key the peer has proven, once the handshake is complete. 0 when there is one. */
int32_t bquic_tls_peer_key(void *tls, uint8_t *out, size_t cap) {
    struct tls *t = tls;
    size_t len = 32;
    EVP_PKEY *peer = t->done ? SSL_get0_peer_rpk(t->ssl) : NULL;
    return peer && cap >= 32 && SSL_get_verify_result(t->ssl) == X509_V_OK && EVP_PKEY_get_raw_public_key(peer, out, &len) == 1 &&
        len == 32 ? 0 : -1;
}

/* Random bytes nobody can guess. 0 when it worked. */
int32_t bquic_random(uint8_t *out, size_t len) { return len <= 65536 && RAND_bytes(out, (int)len) == 1 ? 0 : -1; }
