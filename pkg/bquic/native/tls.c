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
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#ifdef _WIN32
/* Only the once of pthreads is used here. */
#include <windows.h>
typedef INIT_ONCE pthread_once_t;
#define PTHREAD_ONCE_INIT INIT_ONCE_STATIC_INIT
static BOOL CALLBACK bq_run_once(PINIT_ONCE once, PVOID make, PVOID *context) { (void)once; (void)context; ((void (*)(void))make)(); return TRUE; }
static int pthread_once(pthread_once_t *once, void (*make)(void)) { return InitOnceExecuteOnce(once, bq_run_once, (PVOID)make, NULL) ? 0 : 1; }
#else
#include <pthread.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The manifest cannot name a library for one processor only, and the linker stops at one that is for another. */
#if defined(__linux__) && defined(__x86_64__)
#pragma comment(lib, "ssl-x86_64")
#pragma comment(lib, "crypto-x86_64")
#elif defined(__ANDROID__) && defined(__aarch64__)
#pragma comment(lib, "ssl-android-arm64")
#pragma comment(lib, "crypto-android-arm64")
#elif defined(__linux__) && defined(__aarch64__)
#pragma comment(lib, "ssl-arm64")
#pragma comment(lib, "crypto-arm64")
#endif

enum { MESSAGE = 1, READ_SECRET = 2, WRITE_SECRET = 3, PARAMS = 4, ALERT = 5, TROUBLE = 6, REMEMBERED = 7, TICKET = 8 };

/* What a context needs beside OpenSSL's own. It goes when OpenSSL frees the context, which every session keeps alive. */
struct extra {
    uint8_t root[32]; /* the SHA-256 of the only root a client trusts, see `bquic_tls_pin` */
    int verify; /* a client that wants a certificate for the server's name */
    int passes; /* whoever no list of revoked certificates covers */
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
    uint8_t *theirs; /* for a client: the server's parameters, which go into its tickets */
    size_t theirs_len;
    struct piece *first, *last; /* what came in and OpenSSL has not taken */
    uint8_t *out;
    size_t out_len, out_cap;
    uint8_t write_level;
    int done;
    time_t until; /* at a server, when the ticket ends that the client came with */
};

static int extra_index = -1, peer_index = -1;
static pthread_once_t once = PTHREAD_ONCE_INIT;

static void extra_free(void *parent, void *ptr, CRYPTO_EX_DATA *ad, int idx, long argl, void *argp) {
    (void)parent; (void)ad; (void)idx; (void)argl; (void)argp;
    free(ptr);
}

static void make_index(void) {
    extra_index = SSL_CTX_get_ex_new_index(0, NULL, NULL, NULL, extra_free);
    peer_index = SSL_get_ex_new_index(0, NULL, NULL, NULL, extra_free);
}

static int choose_alpn(SSL *ssl, const uint8_t **out, uint8_t *out_len, const uint8_t *in, unsigned in_len, void *arg) {
    const struct extra *x = arg;
    (void)ssl;
    uint8_t *found = NULL;
    if (SSL_select_next_proto(&found, out_len, x->alpn, (unsigned)x->alpn_len, in, in_len) != OPENSSL_NPN_NEGOTIATED)
        return SSL_TLSEXT_ERR_ALERT_FATAL;
    *out = found;
    return SSL_TLSEXT_ERR_OK;
}

/* OpenSSL has checked that the peer holds the key. Here: is it the one that `aim` named? A server takes any, a client without one none. */
static int check_raw_key(X509_STORE_CTX *store, void *arg) {
    (void)arg;
    const SSL *ssl = X509_STORE_CTX_get_ex_data(store, SSL_get_ex_data_X509_STORE_CTX_idx());
    const uint8_t *want = ssl ? SSL_get_ex_data(ssl, peer_index) : NULL;
    EVP_PKEY *peer = X509_STORE_CTX_get0_rpk(store);
    uint8_t key[32];
    size_t len = sizeof key;
    int fine = peer && EVP_PKEY_get_id(peer) == EVP_PKEY_ED25519 && EVP_PKEY_get_raw_public_key(peer, key, &len) == 1 &&
        len == sizeof key && (want ? CRYPTO_memcmp(key, want, sizeof key) == 0 : ssl && SSL_is_server(ssl));
    X509_STORE_CTX_set_error(store, fine ? X509_V_OK : X509_V_ERR_RPK_UNTRUSTED);
    return fine;
}

/* For a client with a raw key: the only key it takes, 32 bytes, and the protocols it offers. Both are empty for all others. */
static int aim(SSL *ssl, const uint8_t *peer, size_t peer_len, const uint8_t *alpn, size_t alpn_len) {
    if (!peer_len && !alpn_len) return 1;
    if (peer_len != 32 || !alpn_len || alpn_len > 65535) return 0;
    uint8_t *own = malloc(32);
    if (!own) return 0;
    memcpy(own, peer, 32);
    if (SSL_set_ex_data(ssl, peer_index, own) != 1) {
        free(own);
        return 0;
    }
    return SSL_set_alpn_protos(ssl, alpn, (unsigned)alpn_len) == 0;
}

/* OpenSSL counts the new one when it makes room, so it would keep one less than it is told. */
void bquic_tls_ctx_tickets(void *ctx, uint32_t most, uint32_t seconds) {
    SSL_CTX_sess_set_cache_size(ctx, (long)most + 1);
    SSL_CTX_set_timeout(ctx, (long)seconds);
}

void bquic_tls_ctx_free(void *ctx) { SSL_CTX_free(ctx); }

/* One more owner, who frees it too. 0 when it worked. */
int32_t bquic_tls_ctx_share(void *ctx) { return SSL_CTX_up_ref(ctx) == 1 ? 0 : -1; }

static int on_ticket(SSL *s, SSL_SESSION *session);

static int shorten_ticket(SSL *ssl, void *arg);

/* What all contexts have in common: TLS 1.3, the ciphers, the protocols in TLS's wire form. A server gives no tickets unless
 * `bquic_tls_new` says so, and remembers here to whom it gave some: each counts once. A client's go to the caller. */
static SSL_CTX *new_ctx(uint32_t is_server, const uint8_t *alpn, size_t alpn_len, struct extra **out) {
    ERR_clear_error();
    if (pthread_once(&once, make_index) != 0 || extra_index < 0 || peer_index < 0 || (is_server && !alpn_len) || alpn_len > 65535) return NULL;
    struct extra *x = calloc(1, sizeof *x + alpn_len);
    SSL_CTX *ctx = SSL_CTX_new(is_server ? TLS_server_method() : TLS_client_method());
    if (!x || !ctx || SSL_CTX_set_ex_data(ctx, extra_index, x) != 1) {
        free(x);
        SSL_CTX_free(ctx);
        return NULL;
    }
    if (alpn_len) memcpy(x->alpn, alpn, x->alpn_len = alpn_len);
    if (SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION) != 1 || SSL_CTX_set_max_proto_version(ctx, TLS1_3_VERSION) != 1 ||
        /* The quickest first. */
        SSL_CTX_set_ciphersuites(ctx, "TLS_AES_128_GCM_SHA256:TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256") != 1 ||
        (!is_server && alpn_len && SSL_CTX_set_alpn_protos(ctx, alpn, (unsigned)alpn_len) != 0)) {
        SSL_CTX_free(ctx);
        return NULL;
    }
    if (is_server) SSL_CTX_set_alpn_select_cb(ctx, choose_alpn, x);
    SSL_CTX_set_num_tickets(ctx, 0);
    SSL_CTX_set_session_cache_mode(ctx, is_server ? SSL_SESS_CACHE_SERVER : SSL_SESS_CACHE_CLIENT | SSL_SESS_CACHE_NO_INTERNAL);
    if (!is_server) SSL_CTX_sess_set_new_cb(ctx, on_ticket);
    if (is_server) {
        bquic_tls_ctx_tickets(ctx, 256, 7200);
        SSL_CTX_set_session_ticket_cb(ctx, shorten_ticket, NULL, NULL);
    }
    *out = x;
    return ctx;
}

/* Raw Ed25519 keys on both sides (RFC 7250), always both proven. A server takes any and tells which. A client's context is for all
 * peers: each session has its own by `aim`, and its protocols too, so `alpn` is empty here. */
void *bquic_tls_ctx_raw(uint32_t is_server, const uint8_t *seed, size_t seed_len, const uint8_t *alpn, size_t alpn_len,
                        const uint8_t *groups, size_t groups_len) {
    static const uint8_t rpk[] = {TLSEXT_cert_type_rpk};
    char names[256];
    struct extra *x;
    if (seed_len != 32 || groups_len >= sizeof names) return NULL;
    SSL_CTX *ctx = new_ctx(is_server, alpn, alpn_len, &x);
    if (!ctx) return NULL;
    if (groups_len) memcpy(names, groups, groups_len);
    names[groups_len] = 0;
    EVP_PKEY *key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, seed_len);
    int ok = key && SSL_CTX_use_PrivateKey(ctx, key) == 1 && SSL_CTX_set1_sigalgs_list(ctx, "ed25519") == 1 &&
        SSL_CTX_set1_client_cert_type(ctx, rpk, sizeof rpk) == 1 && SSL_CTX_set1_server_cert_type(ctx, rpk, sizeof rpk) == 1 &&
        (!groups_len || SSL_CTX_set1_groups_list(ctx, names) == 1);
    EVP_PKEY_free(key);
    if (!ok) {
        SSL_CTX_free(ctx);
        return NULL;
    }
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, NULL);
    SSL_CTX_set_cert_verify_callback(ctx, check_raw_key, NULL);
    return ctx;
}

/* Why it failed, in words that end in a zero. */
static void explain(uint8_t *why, size_t cap, const char *what) {
    unsigned long code = ERR_peek_error();
    if (!cap) return;
    if (code) ERR_error_string_n(code, (char *)why, cap); else snprintf((char *)why, cap, "%s", what);
    ERR_clear_error();
}

/* How many blocks a file in PEM has, -1 when it is damaged. OpenSSL goes on without a word over a block whose first line is spoiled.
 * So each five dashes in a row, and each line that begins with a dash, have to belong to the first or last line of a block, and a
 * long line of base64 to its inside; one of hexadecimal may be a checksum. All else between blocks is a comment. What is in a block has
 * to be one thing to its end, or two blocks became one. note: a file that was cut exactly between two blocks looks whole. */
static int blocks_of(const uint8_t *pem, size_t len) {
    static const char base64[] = "0123456789ABCDEFabcdefGHIJKLMNOPQRSTUVWXYZghijklmnopqrstuvwxyz+/";
    size_t edges = 0, lines = 0;
    int whole = 1, inside = 0;
    for (size_t i = 0, start = 0, plain = 0, hex = 0; i <= len; i++) {
        if (i < len && pem[i] != '\n' && pem[i] != '\r') {
            const char *at = memchr(base64, pem[i], 64);
            plain += at != NULL;
            hex += at && at - base64 < 22;
            continue;
        }
        size_t n = i - start;
        if (n && pem[start] == '-') inside = n >= 10 && !memcmp(pem + start, "-----BEGIN", 10);
        while (n && (pem[start + n - 1] == ' ' || pem[start + n - 1] == '\t')) n--;
        if (!inside && n >= 64 && plain == n && hex < n) whole = 0;
        start = i + 1;
        plain = hex = 0;
    }
    for (size_t i = 0, run = 0; i <= len; i++) {
        if (i < len && pem[i] == '-') {
            lines += i == 0 || pem[i - 1] == '\n' || pem[i - 1] == '\r';
            run++;
            continue;
        }
        edges += run == 5;
        run = 0;
    }
    int blocks = 0;
    char *name, *head;
    unsigned char *data;
    long data_len;
    BIO *b = BIO_new_mem_buf(pem, (int)len);
    for (; b && PEM_read_bio(b, &name, &head, &data, &data_len) == 1; blocks++) {
        const unsigned char *in = data;
        long n = 0;
        int tag, class;
        /* An encrypted key has a head, and nobody can look into it. */
        if (!*head && (ASN1_get_object(&in, &n, &tag, &class, data_len) & 0x80 || in + n != data + data_len)) whole = 0;
        OPENSSL_free(name);
        OPENSSL_free(head);
        OPENSSL_clear_free(data, (size_t)data_len); /* it may be a key */
    }
    whole = whole && b && ERR_GET_REASON(ERR_peek_last_error()) == PEM_R_NO_START_LINE && edges == 4 * (size_t)blocks && lines == 2 * (size_t)blocks;
    BIO_free(b);
    ERR_clear_error();
    return whole ? blocks : -1;
}

/* NULL also for a damaged one. */
static BIO *pem_of(const uint8_t *pem, size_t len) { return len && len <= 1 << 24 && blocks_of(pem, len) > 0 ? BIO_new_mem_buf(pem, (int)len) : NULL; }

/* The next certificate in `pem`. NULL: that was all, or, with `*bad` set, it is none. */
static X509 *next_cert(BIO *pem, int *bad) {
    X509 *cert = PEM_read_bio_X509(pem, NULL, NULL, NULL);
    if (cert) return cert;
    *bad = ERR_GET_REASON(ERR_peek_last_error()) != PEM_R_NO_START_LINE;
    if (!*bad) ERR_clear_error();
    return NULL;
}

/* The server's own certificate, those that lead to a root, and its key. */
static int use_chain(SSL_CTX *ctx, BIO *certs, BIO *keys) {
    int bad = 0;
    X509 *cert = next_cert(certs, &bad);
    int ok = cert && SSL_CTX_use_certificate(ctx, cert) == 1;
    X509_free(cert);
    while (ok && (cert = next_cert(certs, &bad))) {
        ok = SSL_CTX_add_extra_chain_cert(ctx, cert) == 1; /* which takes it over */
        if (!ok) X509_free(cert);
    }
    EVP_PKEY *key = ok && !bad ? PEM_read_bio_PrivateKey(keys, NULL, NULL, NULL) : NULL;
    ok = key && SSL_CTX_use_PrivateKey(ctx, key) == 1 && SSL_CTX_check_private_key(ctx) == 1;
    EVP_PKEY_free(key);
    return ok;
}

static int use_roots(SSL_CTX *ctx, BIO *roots) {
    int bad = 0, count = 0, ok = 1;
    for (X509 *cert; ok && (cert = next_cert(roots, &bad)); count++) {
        ok = X509_STORE_add_cert(SSL_CTX_get_cert_store(ctx), cert) == 1;
        X509_free(cert);
    }
    return ok && !bad && count > 0;
}

static int use_system_roots(SSL_CTX *ctx) {
    if (SSL_CTX_set_default_verify_paths(ctx) != 1) return 0;
#ifdef __linux__
    /* OpenSSL looks where Debian has them. Others have one file, in one of these places. */
    static const char *const files[] = {
        "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem",
        "/etc/pki/tls/cacert.pem", "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
    };
    if (!getenv(X509_get_default_cert_file_env()) && !getenv(X509_get_default_cert_dir_env()))
        for (size_t i = 0; i < sizeof files / sizeof *files; i++)
            if (SSL_CTX_load_verify_locations(ctx, files[i], NULL) == 1) break;
    ERR_clear_error();
#endif
    return 1;
}

/* Certificates (X.509). A server has `certs`, its own first, and `key`. A client that verifies trusts the roots in
 * `certs`, or the system's when there are none. All PEM. NULL: `why` has the reason. */
void *bquic_tls_ctx_cert(uint32_t is_server, uint32_t verify, const uint8_t *certs, size_t certs_len, const uint8_t *key, size_t key_len,
                         const uint8_t *alpn, size_t alpn_len, uint8_t *why, size_t why_cap) {
    struct extra *x;
    ERR_clear_error();
    if (certs_len > 1 << 24 || key_len > 1 << 24) {
        explain(why, why_cap, "certificates too long");
        return NULL;
    }
    SSL_CTX *ctx = new_ctx(is_server, alpn, alpn_len, &x);
    BIO *a = pem_of(certs, certs_len), *b = pem_of(key, key_len);
    int ok = ctx && (is_server ? a && b && use_chain(ctx, a, b) : !verify || (certs_len ? a && use_roots(ctx, a) : use_system_roots(ctx)));
    if (!ok) explain(why, why_cap, "no usable certificate or key, or a damaged one among them");
    BIO_free(a);
    BIO_free(b);
    if (!ok) {
        SSL_CTX_free(ctx);
        return NULL;
    }
    x->verify = !is_server && verify;
    SSL_CTX_set_mode(ctx, SSL_MODE_RELEASE_BUFFERS);
    SSL_CTX_set_verify(ctx, x->verify ? SSL_VERIFY_PEER : SSL_VERIFY_NONE, NULL);
    return ctx;
}

/* A client's own certificate, those that lead to a root, and its key, to show when the server asks. PEM. Before its first
 * connection. 0 when it worked, or `why` has the reason. */
int32_t bquic_tls_show(void *ctx, const uint8_t *certs, size_t certs_len, const uint8_t *key, size_t key_len, uint8_t *why, size_t why_cap) {
    ERR_clear_error();
    BIO *a = pem_of(certs, certs_len), *b = pem_of(key, key_len);
    int ok = a && b && use_chain(ctx, a, b);
    if (!ok) explain(why, why_cap, "a certificate and its key belong together, and neither may be damaged");
    BIO_free(a);
    BIO_free(b);
    /* The roots are for the other side only. */
    SSL_CTX_set_mode(ctx, SSL_MODE_NO_AUTO_CHAIN);
    return ok ? 0 : -1;
}

/* Whoever comes back with a ticket is not checked again. So it ends with the first of the client's certificates, and one that is
 * given to a client that came with a ticket ends when that one would have. OpenSSL asks here before each. */
static int shorten_ticket(SSL *ssl, void *arg) {
    (void)arg;
    struct tls *t = SSL_get_app_data(ssl);
    SSL_SESSION *session = SSL_get0_session(ssl);
    X509 *own = SSL_SESSION_get0_peer(session);
    STACK_OF(X509) *rest = SSL_get_peer_cert_chain(ssl);
    long long left = SSL_SESSION_get_timeout(session);
    if (SSL_session_reused(ssl) && left > t->until - SSL_SESSION_get_time_ex(session)) left = t->until - SSL_SESSION_get_time_ex(session);
    if (left < 0) left = 0;
    for (int i = -1; own && i < (rest ? sk_X509_num(rest) : 0); i++) {
        int days = 0, seconds = 0;
        if (ASN1_TIME_diff(&days, &seconds, NULL, X509_get0_notAfter(i < 0 ? own : sk_X509_value(rest, i))) != 1) return 0;
        long long until = days * 86400LL + seconds;
        if (until < left) left = until > 0 ? until : 0;
    }
    SSL_SESSION_set_timeout(session, (long)left);
    return 1;
}

/* Whether OpenSSL goes by all of `list`. It passes over a list that says only a part (what is new since another, for some reasons,
 * for others' certificates too) or that has something critical it does not know, and over such a line. Whoever is named there would
 * get in by an older list, and nobody would hear of it. */
static int is_plain(X509_CRL *list) {
    int crit = -1, at = -1;
    ISSUING_DIST_POINT *of = X509_CRL_get_ext_d2i(list, NID_issuing_distribution_point, &crit, NULL);
    int kinds = of ? (of->onlyuser > 0) + (of->onlyCA > 0) : 0;
    /* It has to say something, too. */
    int fine = of ? of->indirectCRL <= 0 && !of->onlysomereasons && of->onlyattr <= 0 && kinds <= 1 && (kinds || of->distpoint) : crit == -1;
    ISSUING_DIST_POINT_free(of);
    if (X509_CRL_get_ext_by_NID(list, NID_delta_crl, -1) >= 0) return 0;
    /* 0: a date that it cannot read. */
    const ASN1_TIME *until = X509_CRL_get0_nextUpdate(list);
    if (!X509_cmp_current_time(X509_CRL_get0_lastUpdate(list)) || (until && !X509_cmp_current_time(until))) return 0;
    while (fine && (at = X509_CRL_get_ext_by_critical(list, 1, at)) >= 0) {
        int nid = OBJ_obj2nid(X509_EXTENSION_get_object(X509_CRL_get_ext(list, at)));
        fine = nid == NID_issuing_distribution_point || nid == NID_authority_key_identifier;
    }
    STACK_OF(X509_REVOKED) *lines = X509_CRL_get_REVOKED(list);
    for (int i = 0; fine && i < sk_X509_REVOKED_num(lines); i++) {
        const X509_REVOKED *line = sk_X509_REVOKED_value(lines, i);
        ASN1_ENUMERATED *reason = X509_REVOKED_get_ext_d2i(line, NID_crl_reason, &crit, NULL);
        fine = (reason ? ASN1_ENUMERATED_get(reason) != CRL_REASON_REMOVE_FROM_CRL : crit == -1) &&
            X509_REVOKED_get_ext_by_critical(line, 1, -1) < 0 && X509_REVOKED_get_ext_by_NID(line, NID_certificate_issuer, -1) < 0;
        ASN1_ENUMERATED_free(reason);
    }
    return fine;
}

/* 1: `list` is from whom it says, 0: it is not, -1: that is none of `store`. Of others the certificate comes with the handshake only,
 * and there OpenSSL checks it: until then nobody can tell. */
static int is_signed(X509_STORE *store, X509_CRL *list) {
    X509_STORE_CTX *look = X509_STORE_CTX_new();
    int ok = look && X509_STORE_CTX_init(look, store, NULL, NULL) == 1;
    STACK_OF(X509) *by = ok ? X509_STORE_CTX_get1_certs(look, X509_CRL_get_issuer(list)) : NULL;
    int n = by ? sk_X509_num(by) : 0, crit = -1, fits = 1;
    /* It may say which certificate of that name it means. OpenSSL looks only at the first one it finds, and passes over the list when
     * another is meant. So all that have the key must fit. */
    AUTHORITY_KEYID *which = X509_CRL_get_ext_d2i(list, NID_authority_key_identifier, &crit, NULL);
    if (ok) ok = n > 0 ? 0 : -1;
    for (int i = 0; i < n; i++) {
        X509 *one = sk_X509_value(by, i);
        if (X509_CRL_verify(list, X509_get0_pubkey(one)) != 1) continue;
        ok = 1;
        /* Only then has OpenSSL read the name of its key. */
        fits = fits && (which || crit == -1) && X509_check_purpose(one, -1, 0) == 1 && X509_check_akid(one, which) == X509_V_OK;
    }
    if (!fits) ok = 0;
    AUTHORITY_KEYID_free(which);
    sk_X509_pop_free(by, X509_free);
    X509_STORE_CTX_free(look);
    return ok;
}

static int pass_unlisted(int ok, X509_STORE_CTX *store) {
    if (ok || X509_STORE_CTX_get_error(store) != X509_V_ERR_UNABLE_TO_GET_CRL) return ok;
    X509_STORE_CTX_set_error(store, X509_V_OK);
    return 1;
}

/* What of the check of lists an application gave up. */
enum { UNCHECKED = 1, PASS_UNLISTED = 2, OWN_ONLY = 4 };

/* The key in `store` that signed `list`, for the caller to free, or NULL. */
static EVP_PKEY *signer_of(X509_STORE *store, X509_CRL *list) {
    X509_STORE_CTX *look = X509_STORE_CTX_new();
    int ok = look && X509_STORE_CTX_init(look, store, NULL, NULL) == 1;
    STACK_OF(X509) *by = ok ? X509_STORE_CTX_get1_certs(look, X509_CRL_get_issuer(list)) : NULL;
    EVP_PKEY *key = NULL;
    for (int i = 0; !key && by && i < sk_X509_num(by); i++) {
        key = X509_get0_pubkey(sk_X509_value(by, i));
        if (X509_CRL_verify(list, key) != 1 || EVP_PKEY_up_ref(key) != 1) key = NULL;
    }
    sk_X509_pop_free(by, X509_free);
    X509_STORE_CTX_free(look);
    return key;
}

static int says_the_same(X509_CRL *a, X509_CRL *b, int nid) {
    int i = X509_CRL_get_ext_by_NID(a, nid, -1), k = X509_CRL_get_ext_by_NID(b, nid, -1);
    if (i < 0 || k < 0) return i < 0 && k < 0;
    return !ASN1_OCTET_STRING_cmp(X509_EXTENSION_get_data(X509_CRL_get_ext(a, i)), X509_EXTENSION_get_data(X509_CRL_get_ext(b, k)));
}

enum { BOTH, FIRST, SECOND, NEITHER };

/* Which of two lists counts. BOTH when they have nothing to do with each other, or while the newer one's date lies ahead. NEITHER when
 * nobody can say, or when the older one would count again after that. `key` signed `a`; without one, for nobody here knows the
 * signer, go by what the lists say of it. When only one says something they may be by the same: then no list goes.
 * note: a signature is checked for each two lists, so 100 by one signer in a file take a second. */
static int which_counts(X509_CRL *a, X509_CRL *b, EVP_PKEY *key) {
    if (!X509_CRL_match(a, b) || X509_CRL_cmp(a, b) || !says_the_same(a, b, NID_issuing_distribution_point)) return BOTH;
    int says_a = X509_CRL_get_ext_by_NID(a, NID_authority_key_identifier, -1) >= 0;
    int doubt = !key && says_a != (X509_CRL_get_ext_by_NID(b, NID_authority_key_identifier, -1) >= 0);
    if (key ? X509_CRL_verify(b, key) != 1 : !doubt && !says_the_same(a, b, NID_authority_key_identifier)) return BOTH;
    int newer = ASN1_TIME_compare(X509_CRL_get0_lastUpdate(a), X509_CRL_get0_lastUpdate(b));
    if (newer != 1 && newer != -1) return NEITHER;
    X509_CRL *last = newer == 1 ? a : b, *first = newer == 1 ? b : a;
    if (!doubt && X509_cmp_current_time(X509_CRL_get0_lastUpdate(last)) < 0) return newer == 1 ? FIRST : SECOND;
    const ASN1_TIME *end = X509_CRL_get0_nextUpdate(last), *before = X509_CRL_get0_nextUpdate(first);
    return end && (!before || ASN1_TIME_compare(end, before) < 0) ? NEITHER : BOTH;
}

/* Whether `list` can come into `store` together with the others of `all`: 0, or -6. With `now` it does, and those that it is to
 * replace go, for OpenSSL would come back to an older one that lasts longer. One that is there already, or that a newer one of
 * `all` replaces, changes nothing. */
static int put_beside(X509_STORE *store, STACK_OF(X509_CRL) *all, X509_CRL *list, int now) {
    EVP_PKEY *key = signer_of(store, list);
    int rc = 0, there = 0, late = 0;
    for (int i = 0; i < sk_X509_CRL_num(all); i++) {
        int counts = which_counts(list, sk_X509_CRL_value(all, i), key);
        if (counts == NEITHER && !now) rc = -6;
        if (counts == SECOND) late = 1;
    }
    if (!rc && !late && now && X509_STORE_add_crl(store, list) != 1) rc = -1; /* only without memory */
    if (!rc && !late && X509_STORE_lock(store) != 1) {
        rc = -1;
    } else if (!rc && !late) {
        STACK_OF(X509_OBJECT) *held = X509_STORE_get0_objects(store);
        int bad = 0;
        for (int i = sk_X509_OBJECT_num(held) - 1; i >= 0; i--) {
            X509_CRL *other = X509_OBJECT_get0_X509_CRL(sk_X509_OBJECT_value(held, i));
            if (!other) continue;
            int counts = which_counts(list, other, key);
            if (!X509_CRL_match(list, other)) there = 1;
            if (counts == NEITHER || counts == SECOND) bad = 1;
            /* A handshake under way has references of its own. X509_STORE_CTX_get_by_subject would not: do not ask it for a list. */
            if (now && counts == FIRST) X509_OBJECT_free(sk_X509_OBJECT_delete(held, i));
        }
        X509_STORE_unlock(store);
        if (bad && !there && !now) rc = -6; /* and not when a date came between the two looks */
    }
    EVP_PKEY_free(key);
    return rc;
}

/* Certificates that were taken back: lists (CRLs) in PEM. From then on everybody on the way from a certificate to the root has
 * to be on a list of whoever signed for it, as one that is still good: without such a list, or with one that has run out, the
 * peer is refused. At any time, for the handshakes after it. 0 when it worked. If not, nothing has changed: -2 for a list that was
 * not signed by the one of `ctx`'s roots that it names, -3 for one that names none of them, unless `loose` has UNCHECKED, -4 when there
 * are not `count` lists (0: however many), -5 for one that OpenSSL would not go by, see `is_plain`, -6 for one that is not newer than
 * another by its signer, see `which_counts`, -1 for all else, such as a file with anything but whole lists in it. With PASS_UNLISTED
 * whoever there is no list for is taken, with OWN_ONLY only the peer's own certificate is looked up. */
int32_t bquic_tls_revoked(void *ctx, const uint8_t *lists, size_t len, uint64_t count, uint32_t loose) {
    ERR_clear_error();
    X509_STORE *store = SSL_CTX_get_cert_store(ctx);
    BIO *pem = pem_of(lists, len);
    STACK_OF(X509_CRL) *all = sk_X509_CRL_new_null();
    int rc = pem && all ? 0 : -1;
    for (X509_CRL *list; !rc && (list = PEM_read_bio_X509_CRL(pem, NULL, NULL, NULL));) {
        if (!sk_X509_CRL_push(all, list)) {
            X509_CRL_free(list);
            rc = -1;
        } else {
            int by = is_signed(store, list);
            if (!is_plain(list)) rc = -5; else if (by == 0) rc = -2; else if (by < 0 && !(loose & UNCHECKED)) rc = -3;
        }
    }
    if (!rc && sk_X509_CRL_num(all) != blocks_of(lists, len)) rc = -1;
    if (!rc && count && (uint64_t)sk_X509_CRL_num(all) != count) rc = -4;
    /* First look at all of them, so that nothing has changed when one is not taken. */
    for (int i = 0; !rc && i < sk_X509_CRL_num(all); i++) rc = put_beside(store, all, sk_X509_CRL_value(all, i), 0);
    for (int i = 0; !rc && i < sk_X509_CRL_num(all); i++) rc = put_beside(store, all, sk_X509_CRL_value(all, i), 1);
    if (!rc && X509_STORE_set_flags(store, X509_V_FLAG_CRL_CHECK | (loose & OWN_ONLY ? 0 : X509_V_FLAG_CRL_CHECK_ALL)) != 1) rc = -1;
    struct extra *x = SSL_CTX_get_ex_data(ctx, extra_index);
    if (!rc && x && loose & PASS_UNLISTED) {
        x->passes = 1;
        X509_STORE_set_verify_cb(store, pass_unlisted);
    }
    sk_X509_CRL_pop_free(all, X509_CRL_free);
    BIO_free(pem);
    ERR_clear_error();
    return rc;
}

/* The client has the key of its certificate, which OpenSSL checks elsewhere. The rest is for the application, and nobody is to
 * take the certificate for a proven one. */
static int take_any(X509_STORE_CTX *store, void *arg) {
    (void)arg;
    X509_STORE_CTX_set_error(store, X509_V_ERR_CERT_UNTRUSTED);
    return 1;
}

/* Has a server ask clients for a certificate that leads to one of `roots`, PEM, or with `any` for one that nobody checks.
 * `optional`: whoever has none may come too. Before its first connection. 0 when it worked. */
int32_t bquic_tls_ask(void *ctx, const uint8_t *roots, size_t len, uint32_t optional, uint32_t any) {
    if (any) {
        SSL_CTX_set_cert_verify_callback(ctx, take_any, NULL);
    } else {
        ERR_clear_error();
        BIO *a = pem_of(roots, len);
        int ok = a && use_roots(ctx, a);
        BIO_free(a);
        ERR_clear_error();
        if (!ok) return -1;
    }
    SSL_CTX_set_mode(ctx, SSL_MODE_NO_AUTO_CHAIN);
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER | (optional ? 0 : SSL_VERIFY_FAIL_IF_NO_PEER_CERT), NULL);
    return 0;
}

/* The one we know needs no list of revoked certificates that clears it, for whoever signed it need not be there. */
static int spare_the_pinned(int ok, X509_STORE_CTX *store) {
    STACK_OF(X509) *chain = X509_STORE_CTX_get0_chain(store);
    if (ok || !chain || X509_STORE_CTX_get_error_depth(store) != sk_X509_num(chain) - 1) return ok;
    switch (X509_STORE_CTX_get_error(store)) {
    case X509_V_ERR_UNABLE_TO_GET_CRL:
    case X509_V_ERR_UNABLE_TO_GET_CRL_ISSUER:
    case X509_V_ERR_CRL_SIGNATURE_FAILURE:
    case X509_V_ERR_CRL_HAS_EXPIRED:
        X509_STORE_CTX_set_error(store, X509_V_OK);
        return 1;
    }
    return 0;
}

static int spare_both(int ok, X509_STORE_CTX *store) { return spare_the_pinned(pass_unlisted(ok, store), store); }

/* The last certificate that the server sent has to be the one we know, and is then the only root. The chain to it, the
 * dates and the name are checked as ever. */
static int check_pinned(X509_STORE_CTX *store, void *arg) {
    const struct extra *x = arg;
    STACK_OF(X509) *sent = X509_STORE_CTX_get0_untrusted(store), *roots = sk_X509_new_null();
    int n = sent ? sk_X509_num(sent) : 0, ok = 0;
    X509 *ca = n > 1 ? sk_X509_value(sent, n - 1) : NULL;
    uint8_t hash[EVP_MAX_MD_SIZE];
    unsigned len = 0;
    X509_STORE_CTX_set_error(store, X509_V_ERR_CERT_UNTRUSTED);
    if (ca && roots && X509_digest(ca, EVP_sha256(), hash, &len) == 1 && len == 32 && CRYPTO_memcmp(hash, x->root, 32) == 0 &&
        sk_X509_push(roots, ca) > 0) {
        X509_STORE_CTX_set_error(store, X509_V_OK);
        X509_STORE_CTX_set0_trusted_stack(store, roots);
        /* It need not have signed itself. */
        X509_STORE_CTX_set_flags(store, X509_V_FLAG_PARTIAL_CHAIN);
        X509_STORE_CTX_set_verify_cb(store, x->passes ? spare_both : spare_the_pinned);
        ok = X509_verify_cert(store) == 1;
        X509_STORE_CTX_set0_trusted_stack(store, NULL);
    }
    sk_X509_free(roots);
    return ok;
}

/* Only for a client that verifies, and before its first connection. 0 when it worked. */
int32_t bquic_tls_pin(void *ctx, const uint8_t *sha256, size_t len) {
    struct extra *x = SSL_CTX_get_ex_data(ctx, extra_index);
    if (!x || !x->verify || len != 32) return -1;
    memcpy(x->root, sha256, 32);
    SSL_CTX_set_cert_verify_callback(ctx, check_pinned, x);
    return 0;
}

/* Tells the server which name we want and OpenSSL for which its certificate has to be: a host's, or the 4 or 16 bytes of an
 * address. A client that verifies has to have one. */
static int set_name(SSL *ssl, const uint8_t *name, size_t len, uint32_t is_ip) {
    const struct extra *x = SSL_CTX_get_ex_data(SSL_get_SSL_CTX(ssl), extra_index);
    char host[256];
    if (!x) return 0;
    if (len == 0) return !x->verify;
    if (is_ip ? len != 4 && len != 16 : len >= sizeof host || memchr(name, 0, len) != NULL) return 0;
    if (!is_ip) {
        memcpy(host, name, len);
        host[len] = 0;
        if (SSL_set_tlsext_host_name(ssl, host) != 1) return 0;
    }
    if (!x->verify) return 1;
    X509_VERIFY_PARAM *param = SSL_get0_param(ssl);
    X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
    return (is_ip ? X509_VERIFY_PARAM_set1_ip(param, name, len) : X509_VERIFY_PARAM_set1_host(param, host, len)) == 1;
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
    int early = level == OSSL_RECORD_PROTECTION_LEVEL_EARLY;
    const SSL_CIPHER *c = early ? SSL_SESSION_get0_cipher(SSL_get0_session(s)) : SSL_get_pending_cipher(s);
    if (!c) c = SSL_get_current_cipher(s);
    if (!c) return 0;
    uint8_t *at = record(t, writes ? WRITE_SECRET : READ_SECRET, (uint8_t)level, len + 2);
    if (!at) return 0;
    uint16_t id = SSL_CIPHER_get_protocol_id(c);
    at[0] = (uint8_t)(id >> 8);
    at[1] = (uint8_t)id;
    memcpy(at + 2, secret, len);
    /* No message goes out in 0-RTT: a second ClientHello is an Initial one. */
    if (writes && !early) t->write_level = (uint8_t)level;
    if (writes && level == OSSL_RECORD_PROTECTION_LEVEL_HANDSHAKE && SSL_is_server(s) && SSL_session_reused(s)) {
        SSL_SESSION *used = SSL_get0_session(s);
        /* When it ends, and not how long it has: the client decides how long it takes until it gets the next one. Another connection may
         * have the same session, so nothing is written into it. */
        t->until = SSL_SESSION_get_time_ex(used) + (time_t)SSL_SESSION_get_timeout(used);
        /* A ticket counts once. OpenSSL sees to that itself only where the server takes 0-RTT. */
        SSL_CTX_remove_session(SSL_get_SSL_CTX(s), used);
    }
    return 1;
}

static int on_params(SSL *s, const uint8_t *params, size_t len, void *arg) {
    struct tls *t = arg;
    uint8_t *at = record(t, PARAMS, 0, len);
    if (!at) return 0;
    if (len) memcpy(at, params, len);
    if (SSL_is_server(s) || len == 0) return 1;
    free(t->theirs);
    t->theirs = malloc(len);
    t->theirs_len = t->theirs ? len : 0;
    if (t->theirs) memcpy(t->theirs, params, len);
    return 1;
}

/* A ticket as the caller gets it: SHA-256 of the rest, and the session with the server's parameters in it. */
static int on_ticket(SSL *s, SSL_SESSION *session) {
    struct tls *t = SSL_get_app_data(s);
    if (!t || !t->theirs || SSL_SESSION_set1_ticket_appdata(session, t->theirs, t->theirs_len) != 1) return 0;
    int len = i2d_SSL_SESSION(session, NULL);
    uint8_t *at = len > 0 ? record(t, TICKET, 0, 32 + (size_t)len) : NULL;
    if (!at) return 0;
    uint8_t *end = at + 32;
    i2d_SSL_SESSION(session, &end);
    SHA256(at + 32, (size_t)len, at);
    return 0; /* we keep no reference */
}

/* Goes on with the session of a ticket. One that is damaged, too old or not for `bind` changes nothing. `early`: with 0-RTT, if the
 * server takes any. */
static void use_ticket(struct tls *t, const uint8_t *bind, const uint8_t *ticket, size_t len, int early) {
    uint8_t hash[32];
    if (len <= 32 || len > 1 << 20 || !SHA256(ticket + 32, len - 32, hash) || CRYPTO_memcmp(hash, ticket, 32) != 0) return;
    const uint8_t *at = ticket + 32;
    SSL_SESSION *session = d2i_SSL_SESSION(NULL, &at, (long)(len - 32));
    unsigned bound = 0;
    const uint8_t *to = session ? SSL_SESSION_get0_id_context(session, &bound) : NULL;
    /* On Linux time() is up to some milliseconds behind the clock that OpenSSL asks, so a fresh ticket can come from the next second. */
    time_t age = session ? time(NULL) + 1 - SSL_SESSION_get_time_ex(session) : 0;
    void *theirs = NULL;
    size_t theirs_len = 0;
    if (session && !early) SSL_SESSION_set_max_early_data(session, 0);
    if (session && at == ticket + len && bound == 32 && CRYPTO_memcmp(to, bind, 32) == 0 && SSL_SESSION_is_resumable(session) &&
        age >= 0 && (unsigned long)age <= SSL_SESSION_get_ticket_lifetime_hint(session) && SSL_set_session(t->ssl, session) == 1 &&
        SSL_SESSION_get0_ticket_appdata(session, &theirs, &theirs_len) == 1 && theirs_len &&
        SSL_set_quic_tls_early_data_enabled(t->ssl, 1) == 1) {
        uint8_t *out = record(t, REMEMBERED, 0, theirs_len);
        if (out) memcpy(out, theirs, theirs_len); else SSL_set_quic_tls_early_data_enabled(t->ssl, 0);
    }
    SSL_SESSION_free(session);
    ERR_clear_error();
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
    /* QUIC has no close_notify, and without one SSL_free takes the last ticket out of the cache, see its manual page. */
    if (t->ssl) SSL_set_shutdown(t->ssl, SSL_SENT_SHUTDOWN | SSL_RECEIVED_SHUTDOWN);
    SSL_free(t->ssl);
    while (t->first) {
        struct piece *next = t->first->next;
        free(t->first);
        t->first = next;
    }
    OPENSSL_clear_free(t->out, t->out_cap);
    free(t->params);
    free(t->theirs);
    free(t);
}

/* `params`: our transport parameters, encoded. `name`: the server's, for a client; see `set_name`. `bind`: 32 bytes for all
 * that has to be the same for a ticket to count. `tickets`: 1: a server gives some and takes 0-RTT, a client tries that with
 * `ticket`. 2: only for a shorter handshake. 0: a server gives none. */
void *bquic_tls_new(void *ctx, uint32_t is_server, const uint8_t *name, size_t name_len, uint32_t is_ip, const uint8_t *params, size_t params_len,
                    const uint8_t *bind, size_t bind_len, uint32_t tickets, const uint8_t *ticket, size_t ticket_len,
                    const uint8_t *peer, size_t peer_len, const uint8_t *alpn, size_t alpn_len) {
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
    if (!is_server && (!set_name(t->ssl, name, name_len, is_ip) || !aim(t->ssl, peer, peer_len, alpn, alpn_len))) goto fail;
    if (is_server) SSL_set_accept_state(t->ssl); else SSL_set_connect_state(t->ssl);
    SSL_set_app_data(t->ssl, t);
    if (bind_len != 32 || SSL_set_session_id_context(t->ssl, bind, 32) != 1) goto fail;
    if (is_server && tickets == 1 && (SSL_set_num_tickets(t->ssl, 2) != 1 || SSL_set_quic_tls_early_data_enabled(t->ssl, 1) != 1)) goto fail;
    if (is_server && tickets == 2) {
        if (SSL_set_num_tickets(t->ssl, 1) != 1) goto fail;
        /* It still gives tickets, but keeps what they stand for itself. */
        SSL_set_options(t->ssl, SSL_OP_NO_TICKET);
    }
    if (!is_server) use_ticket(t, bind, ticket, ticket_len, tickets == 1);
    return t;
fail:
    bquic_tls_free(t);
    return NULL;
}

/* What is wrong with the peer's certificate, or else what OpenSSL says. */
static void say_why(SSL *ssl, uint8_t *why, size_t cap) {
    long verdict = SSL_get_verify_result(ssl);
    if (verdict == X509_V_OK) {
        explain(why, cap, "TLS failed");
        return;
    }
    snprintf((char *)why, cap, "%s", verdict == X509_V_ERR_RPK_UNTRUSTED ? "the peer holds another key" : X509_verify_cert_error_string(verdict));
    ERR_clear_error();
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
        /* With 0-RTT a server's call also returns 1 when its own Finished or a HelloRetryRequest is out: nothing is proven yet. */
        t->done = rc == 1 && SSL_is_init_finished(t->ssl);
        /* OpenSSL 3.5.10 would offer 0-RTT in a second ClientHello too, which the server refuses (its issue 33934). It looks
         * here whether to, and the first is out. */
        if (!t->done && !SSL_is_server(t->ssl) && SSL_get0_session(t->ssl)) SSL_SESSION_set_max_early_data(SSL_get0_session(t->ssl), 0);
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
    if (rc == 1) return t->done;
    if (SSL_get_error(t->ssl, rc) == SSL_ERROR_WANT_READ) return t->done;
    char why[256] = "TLS failed";
    say_why(t->ssl, (uint8_t *)why, sizeof why);
    uint8_t *at = record(t, TROUBLE, 0, strlen(why));
    if (at) memcpy(at, why, strlen(why));
    ERR_clear_error();
    return -1;
}

/* Whether the server took 0-RTT, once the handshake is complete. */
int32_t bquic_tls_early_taken(void *tls) { return SSL_get_early_data_status(((struct tls *)tls)->ssl) == SSL_EARLY_DATA_ACCEPTED; }

/* Whether a ticket was taken. */
int32_t bquic_tls_resumed(void *tls) { return SSL_session_reused(((struct tls *)tls)->ssl); }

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

/* The TLS name of the key exchange both agreed on; 0 before there is one, or without room for it. */
size_t bquic_tls_group(void *tls, uint8_t *out, size_t cap) {
    const char *name = SSL_get0_group_name(((struct tls *)tls)->ssl);
    size_t len = name ? strlen(name) : 0;
    if (len == 0 || len > cap) return 0;
    memcpy(out, name, len);
    return len;
}

/* Bytes that only the two ends know, for the application (RFC 8446, section 7.5), once the handshake is complete. 0 when it
 * worked. */
int32_t bquic_tls_export(void *tls, const uint8_t *label, size_t label_len, const uint8_t *context, size_t context_len, uint8_t *out, size_t len) {
    struct tls *t = tls;
    return t->done && SSL_export_keying_material(t->ssl, out, len, (const char *)label, label_len, context, context_len, 1) == 1 ? 0 : -1;
}

/* The key the peer has proven, once the handshake is complete. 0 when there is one. */
int32_t bquic_tls_peer_key(void *tls, uint8_t *out, size_t cap) {
    struct tls *t = tls;
    size_t len = 32;
    EVP_PKEY *peer = t->done ? SSL_get0_peer_rpk(t->ssl) : NULL;
    return peer && cap >= 32 && SSL_get_verify_result(t->ssl) == X509_V_OK && EVP_PKEY_get_raw_public_key(peer, out, &len) == 1 &&
        len == 32 ? 0 : -1;
}

/* The certificates that prove the peer, once the handshake is complete: its own, then those up to the root that we trust, or
 * after a ticket only its own. DER, each with its length before it, 4 bytes, the lowest first. Gives the length of all and
 * writes them if there is room. 0: there are none, or nobody checked. With `shown`: those that the peer sent, checked or not. It
 * has the key of the first; nothing else is proven. */
size_t bquic_tls_peer_certs(void *tls, uint32_t shown, uint8_t *out, size_t cap) {
    struct tls *t = tls;
    int fine = shown || SSL_get_verify_mode(t->ssl) != SSL_VERIFY_NONE && SSL_get_verify_result(t->ssl) == X509_V_OK;
    X509 *own = t->done && fine ? SSL_get0_peer_certificate(t->ssl) : NULL;
    STACK_OF(X509) *chain = !own ? NULL : shown ? SSL_get_peer_cert_chain(t->ssl) : SSL_get0_verified_chain(t->ssl);
    /* OpenSSL leaves the client's own out of what it sent. */
    int apart = !chain || (shown && SSL_is_server(t->ssl));
    size_t need = 0;
    for (int i = -apart; own && i < (chain ? sk_X509_num(chain) : 0); i++) {
        X509 *cert = i < 0 ? own : sk_X509_value(chain, i);
        int len = i2d_X509(cert, NULL);
        if (len <= 0) return 0;
        if (cap >= need + 4 + (size_t)len) {
            for (int k = 0; k < 4; k++) out[need + (size_t)k] = (uint8_t)((unsigned)len >> 8 * k);
            uint8_t *at = out + need + 4;
            i2d_X509(cert, &at);
        }
        need += 4 + (size_t)len;
    }
    return need;
}

/* Random bytes nobody can guess. 0 when it worked. */
int32_t bquic_random(uint8_t *out, size_t len) { return len <= 65536 && RAND_bytes(out, (int)len) == 1 ? 0 : -1; }

/* TLS over a byte stream that the caller moves: one end of it, with a context of either kind. */
struct pipe {
    SSL *ssl; /* owns the BIO whose data this is */
    /* The caller's, lent for one call. */
    const uint8_t *in;
    size_t in_len;
    uint8_t *out;
    size_t out_len, out_cap;
    BIO *held; /* sealed bytes for which there was no room, or NULL */
    int updates; /* the peer's KeyUpdates among the last so many bytes */
    size_t heard;
};

/* More KeyUpdates than that for so many bytes, and the peer is given up: each costs us two new keys and an answer, which
 * waits in `held` for as long as the peer reads nothing. An honest one sends one in millions of records. */
enum { UPDATES_MOST = 4, UPDATES_PER = 1 << 20 };

static void pipe_saw(int writes, int version, int type, const void *data, size_t len, SSL *ssl, void *arg) {
    struct pipe *p = arg;
    (void)version; (void)ssl;
    if (!writes && type == SSL3_RT_HANDSHAKE && len && *(const uint8_t *)data == SSL3_MT_KEY_UPDATE) p->updates++;
}

static int pipe_read(BIO *b, char *to, int len) {
    struct pipe *p = BIO_get_data(b);
    BIO_clear_retry_flags(b);
    if (len <= 0) return 0;
    if (p->updates > UPDATES_MOST) return -1;
    if (!p->in_len) {
        BIO_set_retry_read(b);
        return -1;
    }
    size_t n = p->in_len < (size_t)len ? p->in_len : (size_t)len;
    memcpy(to, p->in, n);
    p->in += n;
    p->in_len -= n;
    return (int)n;
}

static int pipe_write(BIO *b, const char *from, int len) {
    struct pipe *p = BIO_get_data(b);
    BIO_clear_retry_flags(b);
    if (len <= 0) return 0;
    if (!p->held && p->out_cap - p->out_len >= (size_t)len) {
        memcpy(p->out + p->out_len, from, (size_t)len);
        p->out_len += (size_t)len;
        return len;
    }
    if (!p->held && !(p->held = BIO_new(BIO_s_mem()))) return -1;
    return BIO_write(p->held, from, len);
}

static long pipe_ctrl(BIO *b, int cmd, long num, void *ptr) {
    (void)b; (void)num; (void)ptr;
    return cmd == BIO_CTRL_FLUSH;
}

static BIO_METHOD *pipe_method;
static pthread_once_t pipe_once = PTHREAD_ONCE_INIT;

static void make_pipe_method(void) {
    BIO_METHOD *m = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "pipe");
    if (!m) return;
    BIO_meth_set_read(m, pipe_read);
    BIO_meth_set_write(m, pipe_write);
    BIO_meth_set_ctrl(m, pipe_ctrl);
    pipe_method = m;
}

void bquic_pipe_free(void *pipe) {
    struct pipe *p = pipe;
    if (!p) return;
    SSL_free(p->ssl);
    BIO_free(p->held);
    free(p);
}

/* `name`: the server's, for a client; see `set_name`. The client's first words wait for `seal` then. */
void *bquic_pipe_new(void *ctx, uint32_t is_server, const uint8_t *name, size_t name_len, uint32_t is_ip,
                     const uint8_t *peer, size_t peer_len, const uint8_t *alpn, size_t alpn_len) {
    ERR_clear_error();
    struct pipe *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    BIO *bio = pthread_once(&pipe_once, make_pipe_method) == 0 && pipe_method ? BIO_new(pipe_method) : NULL;
    p->ssl = SSL_new(ctx);
    if (!p->ssl || !bio) {
        BIO_free(bio);
        goto fail;
    }
    BIO_set_data(bio, p);
    BIO_set_init(bio, 1);
    SSL_set_bio(p->ssl, bio, bio);
    SSL_set_msg_callback(p->ssl, pipe_saw);
    SSL_set_msg_callback_arg(p->ssl, p);
    SSL_set_mode(p->ssl, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (is_server) {
        SSL_set_accept_state(p->ssl);
        return p;
    }
    if (!set_name(p->ssl, name, name_len, is_ip) || !aim(p->ssl, peer, peer_len, alpn, alpn_len)) goto fail;
    SSL_set_connect_state(p->ssl);
    int rc = SSL_do_handshake(p->ssl);
    if (rc == 1 || SSL_get_error(p->ssl, rc) == SSL_ERROR_WANT_READ) return p;
fail:
    ERR_clear_error();
    bquic_pipe_free(p);
    return NULL;
}

/* Opens what came, and moves the handshake on. `used` of `data` is taken; the rest is for the next call.
 * 0: that was all, 1: `out` is full, 2: the peer has ended it properly, -1: it failed, and `why` has the reason. */
int32_t bquic_pipe_open(void *pipe, const uint8_t *data, size_t len, size_t *used, uint8_t *out, size_t cap, size_t *opened,
                        uint8_t *why, size_t why_cap) {
    struct pipe *p = pipe;
    size_t n = 0;
    int rc = 1;
    p->in = data;
    p->in_len = len;
    *opened = 0;
    ERR_clear_error();
    while (*opened < cap && (rc = SSL_read_ex(p->ssl, out + *opened, cap - *opened, &n)) == 1) {
        *opened += n;
        p->heard += n;
        if (p->heard >= UPDATES_PER) p->heard = 0, p->updates = 0;
    }
    *used = len - p->in_len;
    p->in = NULL;
    p->in_len = 0;
    if (rc == 1) return 1;
    int kind = SSL_get_error(p->ssl, rc);
    if (kind == SSL_ERROR_WANT_READ) {
        /* 33 KiB for each connection. It refuses while part of a record lies there. */
        if (SSL_is_init_finished(p->ssl)) (void)SSL_free_buffers(p->ssl);
        return 0;
    }
    if (kind == SSL_ERROR_ZERO_RETURN) return 2;
    if (p->updates > UPDATES_MOST) {
        ERR_clear_error();
        explain(why, why_cap, "too many key updates");
    } else {
        say_why(p->ssl, why, why_cap);
    }
    return -1;
}

/* Puts into `out` what waits for the peer and then `data`, sealed; none of `data` before the handshake is over, for nothing
 * may be said to somebody who has proven nothing. 0: that was all, 1: once more, with room, -1: it failed. */
int32_t bquic_pipe_seal(void *pipe, const uint8_t *data, size_t len, size_t *taken, uint8_t *out, size_t cap, size_t *sealed) {
    struct pipe *p = pipe;
    *taken = *sealed = 0;
    if (p->held) {
        int n = BIO_read(p->held, out, cap > 1 << 30 ? 1 << 30 : (int)cap);
        if (n > 0) *sealed = (size_t)n;
        if (BIO_ctrl_pending(p->held) > 0) return 1;
        BIO_free(p->held);
        p->held = NULL;
    }
    if (len == 0 || !SSL_is_init_finished(p->ssl)) return 0;
    p->out = out;
    p->out_len = *sealed;
    p->out_cap = cap;
    ERR_clear_error();
    int rc = 1;
    while (rc == 1 && *taken < len && !p->held) {
        size_t n = 0;
        rc = SSL_write_ex(p->ssl, data + *taken, len - *taken, &n);
        *taken += n;
    }
    *sealed = p->out_len;
    p->out = NULL;
    p->out_len = p->out_cap = 0;
    if (rc != 1) return -1;
    (void)SSL_free_buffers(p->ssl);
    return p->held != NULL;
}

/* As `bquic_tls_export`, for a pipe, and never after a resumed handshake: whoever signs this proves something about this one.
 * 1: the handshake is not over. */
int32_t bquic_pipe_export(void *pipe, const uint8_t *label, size_t label_len, const uint8_t *context, size_t context_len, uint8_t *out, size_t len) {
    struct pipe *p = pipe;
    ERR_clear_error();
    if (!SSL_is_init_finished(p->ssl)) return 1;
    return !SSL_session_reused(p->ssl) &&
        SSL_export_keying_material(p->ssl, out, len, (const char *)label, label_len, context, context_len, 1) == 1 ? 0 : -1;
}

/* New keys for both directions, once the handshake is over. `seal` has what tells the peer. 0 when it worked. */
int32_t bquic_pipe_rekey(void *pipe) {
    struct pipe *p = pipe;
    ERR_clear_error();
    return SSL_is_init_finished(p->ssl) && SSL_key_update(p->ssl, SSL_KEY_UPDATE_REQUESTED) == 1 && SSL_do_handshake(p->ssl) == 1 ? 0 : -1;
}
