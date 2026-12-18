/*
 * dns_bridge.c -- getaddrinfo/gethostbyname diagnostics + musl-thread safety.
 *
 * Android's bionic resolver keeps its per-thread state in bionic TLS
 * (tpidr_el0).  libb.so overrides libc.so for HAP .so files, but we do NOT
 * provide our own resolver: getaddrinfo/gethostbyname resolve to bionic's
 * libc.so.  That is normally fine because musl threads created through
 * clone_bridge.c are bionic pthreads (real bionic TLS).
 *
 * Some vendor ROMs (e.g. LineageOS builds whose netd DNS proxy is unhealthy)
 * fail *all* bionic getaddrinfo() calls (EAI_NODATA) for processes that lack
 * INTERNET, while a raw UDP query to the configured DNS server still works.
 * For those devices we fall back to a minimal UDP A-record resolver using the
 * DNS servers reported by Android's ConnectivityManager (read from
 * /proc/net/... or getprop net.dns1), so in-process consumers such as the
 * media player's dlcore can still resolve hosts.
 *
 * All functions forward to bionic first; the fallback is only used when the
 * bionic call fails and the host resolves via UDP DNS.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <android/log.h>
#include <jni.h>

#define TAG "HOA-DNS"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, TAG, __VA_ARGS__)

static int (*bionic_getaddrinfo)(const char *, const char *,
                                 const struct addrinfo *, struct addrinfo **);
static struct hostent *(*bionic_gethostbyname)(const char *);
static void (*bionic_freeaddrinfo)(struct addrinfo *);

/* Resolve bionic's resolver entry points eagerly from a constructor: dlsym()
 * from a musl-created thread is unsafe (the dynamic linker touches bionic
 * per-thread state), and these get called from arbitrary HAP worker threads. */
__attribute__((constructor))
static void dns_bridge_init(void)
{
    void *libc = dlopen("libc.so", RTLD_NOW | RTLD_NOLOAD);
    if (!libc) libc = dlopen("libc.so", RTLD_NOW | RTLD_GLOBAL);
    bionic_getaddrinfo = (int (*)(const char *, const char *,
                                  const struct addrinfo *,
                                  struct addrinfo **))
        (libc ? dlsym(libc, "getaddrinfo") : NULL);
    if (!bionic_getaddrinfo)
        bionic_getaddrinfo = (int (*)(const char *, const char *,
                                      const struct addrinfo *,
                                      struct addrinfo **))
            dlsym(RTLD_NEXT, "getaddrinfo");
    bionic_gethostbyname =
        (struct hostent *(*)(const char *))(libc ? dlsym(libc, "gethostbyname") : NULL);
    if (!bionic_gethostbyname)
        bionic_gethostbyname =
            (struct hostent *(*)(const char *))dlsym(RTLD_NEXT, "gethostbyname");
    bionic_freeaddrinfo =
        (void (*)(struct addrinfo *))(libc ? dlsym(libc, "freeaddrinfo") : NULL);
    if (!bionic_freeaddrinfo)
        bionic_freeaddrinfo =
            (void (*)(struct addrinfo *))dlsym(RTLD_NEXT, "freeaddrinfo");
}

static void resolve_bionic(void)
{
    if (!bionic_getaddrinfo)
        dns_bridge_init();
}

/* ── minimal UDP DNS A-record resolver (no netd dependency) ───────────
 *
 * Used only when bionic's resolver fails.  Reads nameservers from
 * /system/etc/resolv.conf (if present) and the Android net.dns* properties
 * via __system_property_get-like reads of /proc/net/... is not available;
 * instead use the well-known private DNS server from the active network (we
 * can also try the gateway).  Query format: A record, class IN.
 */
/* DNS server list pushed from HoaNetConnBridge (Kotlin) via JNI.  On many
 * vendor ROMs /proc/net/... and system properties do not expose the resolver
 * addresses, but ConnectivityManager.getLinkProperties().dnsServers does. */
static uint32_t g_jni_dns[8];
static int g_jni_dns_count = 0;
static pthread_mutex_t g_jni_dns_mu = PTHREAD_MUTEX_INITIALIZER;

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_net_HoaNetConnBridge_nativeSetDnsServers(JNIEnv *env, jclass cls,
                                                               jstring servers)
{
    (void)cls;
    if (!env || !servers) return;
    const char *s = (*env)->GetStringUTFChars(env, servers, NULL);
    if (!s) return;
    uint32_t tmp[8];
    int n = 0;
    const char *p = s;
    while (*p && n < 8) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        char buf[64];
        if (len >= sizeof(buf)) len = sizeof(buf) - 1;
        memcpy(buf, p, len);
        buf[len] = 0;
        struct in_addr a;
        if (inet_pton(AF_INET, buf, &a) == 1)
            tmp[n++] = a.s_addr;
        if (!comma) break;
        p = comma + 1;
    }
    (*env)->ReleaseStringUTFChars(env, servers, s);
    if (n > 0) {
        pthread_mutex_lock(&g_jni_dns_mu);
        memcpy(g_jni_dns, tmp, sizeof(uint32_t) * (size_t)n);
        g_jni_dns_count = n;
        pthread_mutex_unlock(&g_jni_dns_mu);
    }
}

static int read_dns_servers(uint32_t *out, int max)
{
    int n = 0;
    pthread_mutex_lock(&g_jni_dns_mu);
    for (int i = 0; i < g_jni_dns_count && n < max; i++)
        out[n++] = g_jni_dns[i];
    pthread_mutex_unlock(&g_jni_dns_mu);
    if (n > 0) return n;
    FILE *f = fopen("/system/etc/resolv.conf", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f) && n < max) {
            char *p = strstr(line, "nameserver");
            if (!p) continue;
            p += strlen("nameserver");
            while (*p == ' ' || *p == '\t') p++;
            struct in_addr a;
            if (inet_pton(AF_INET, p, &a) == 1)
                out[n++] = a.s_addr;
        }
        fclose(f);
    }
    if (n == 0) {
        /* Try Android properties through libb's own getprop helper: property
         * values are also exposed via /proc/self... not directly; use
         * __system_property_get from bionic. */
        char *(*getprop)(const char *, char *) =
            (char *(*)(const char *, char *))dlsym(RTLD_DEFAULT,
                                                   "__system_property_get");
        if (getprop) {
            char val[64];
            for (int i = 1; i <= 4 && n < max; i++) {
                char key[16];
                snprintf(key, sizeof(key), "net.dns%d", i);
                val[0] = 0;
                getprop(key, val);
                if (val[0]) {
                    struct in_addr a;
                    if (inet_pton(AF_INET, val, &a) == 1)
                        out[n++] = a.s_addr;
                }
            }
        }
    }
    return n;
}

/* Query a single name via UDP to `dns`.  Returns IPv4 (network order) or 0. */
static uint32_t dns_query_a(uint32_t dns_ip, const char *host, int timeout_ms)
{
    uint8_t pkt[512];
    size_t o = 0;
    uint16_t id = (uint16_t)(getpid() & 0xffff);
    pkt[o++] = (uint8_t)(id >> 8); pkt[o++] = (uint8_t)id;
    pkt[o++] = 0x01; pkt[o++] = 0x00;      /* RD */
    pkt[o++] = 0; pkt[o++] = 1;            /* QDCOUNT */
    pkt[o++] = 0; pkt[o++] = 0;            /* ANCOUNT */
    pkt[o++] = 0; pkt[o++] = 0;
    pkt[o++] = 0; pkt[o++] = 0;
    /* QNAME */
    const char *p = host;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        if (len == 0 || len > 63 || o + len + 2 >= sizeof(pkt)) return 0;
        pkt[o++] = (uint8_t)len;
        memcpy(pkt + o, p, len);
        o += len;
        if (!dot) break;
        p = dot + 1;
    }
    pkt[o++] = 0;
    pkt[o++] = 0x00; pkt[o++] = 0x01;      /* QTYPE A */
    pkt[o++] = 0x00; pkt[o++] = 0x01;      /* QCLASS IN */

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 0;
    struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(53);
    sa.sin_addr.s_addr = dns_ip;
    if (sendto(fd, pkt, o, 0, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        close(fd);
        return 0;
    }
    uint8_t resp[1024];
    ssize_t r = recv(fd, resp, sizeof(resp), 0);
    close(fd);
    if (r < 12) return 0;
    if (resp[0] != pkt[0] || resp[1] != pkt[1]) return 0;
    if ((resp[2] & 0x80) == 0) return 0;   /* not a response */
    if ((resp[3] & 0x0f) != 0) return 0;   /* rcode != NOERROR */
    uint16_t qd = (uint16_t)((resp[4] << 8) | resp[5]);
    uint16_t an = (uint16_t)((resp[6] << 8) | resp[7]);
    size_t pos = 12;
    for (uint16_t i = 0; i < qd && pos < (size_t)r; i++) {
        /* skip name */
        while (pos < (size_t)r) {
            uint8_t len = resp[pos];
            if (len == 0) { pos++; break; }
            if ((len & 0xc0) == 0xc0) { pos += 2; break; }
            pos += 1 + len;
        }
        pos += 4; /* QTYPE + QCLASS */
    }
    for (uint16_t i = 0; i < an && pos + 12 <= (size_t)r; i++) {
        /* skip name (with compression pointers) */
        while (pos < (size_t)r) {
            uint8_t len = resp[pos];
            if (len == 0) { pos++; break; }
            if ((len & 0xc0) == 0xc0) { pos += 2; break; }
            pos += 1 + len;
        }
        if (pos + 10 > (size_t)r) break;
        uint16_t rtype = (uint16_t)((resp[pos] << 8) | resp[pos + 1]);
        uint16_t rclass = (uint16_t)((resp[pos + 2] << 8) | resp[pos + 3]);
        uint16_t rdlen = (uint16_t)((resp[pos + 8] << 8) | resp[pos + 9]);
        pos += 10;
        if (pos + rdlen > (size_t)r) break;
        if (rtype == 1 /* A */ && rclass == 1 && rdlen == 4) {
            uint32_t ip;
            memcpy(&ip, resp + pos, 4);
            return ip;
        }
        pos += rdlen;
    }
    return 0;
}

/* Try all configured DNS servers; returns IPv4 (network order) or 0. */
static uint32_t fallback_resolve(const char *host)
{
    uint32_t servers[8];
    int n = read_dns_servers(servers, 8);
    for (int i = 0; i < n; i++) {
        uint32_t ip = dns_query_a(servers[i], host, 2000);
        if (ip) return ip;
    }
    /* Last resort: well-known public resolvers. */
    static const char *kPublic[] = { "223.5.5.5", "119.29.29.29", "8.8.8.8" };
    for (size_t i = 0; i < sizeof(kPublic) / sizeof(kPublic[0]); i++) {
        struct in_addr a;
        if (inet_pton(AF_INET, kPublic[i], &a) != 1) continue;
        uint32_t ip = dns_query_a(a.s_addr, host, 2500);
        if (ip) return ip;
    }
    return 0;
}

/*
 * OHOS musl and Android bionic disagree on the layout of `struct addrinfo`:
 *   musl:   ..., ai_addrlen, ai_addr,      ai_canonname, ai_next
 *   bionic: ..., ai_addrlen, ai_canonname, ai_addr,      ai_next
 * HAP .so files are compiled against musl headers, so results handed back to
 * them must use the musl order.  `struct addrinfo` itself is kept as bionic's
 * for the dlsym'd bionic resolver; the fallback chain is built in this
 * musl-layout twin.
 */
struct hoa_addrinfo_musl {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    socklen_t ai_addrlen;
    struct sockaddr *ai_addr;
    char *ai_canonname;
    struct hoa_addrinfo_musl *ai_next;
};

/* Registry of fallback chains we allocated, so freeaddrinfo() can tell them
 * apart from bionic's own results (whose layout would make bionic's free
 * touch the wrong fields). */
#define HOA_AI_REG_MAX 32
static struct hoa_addrinfo_musl *g_hoa_ai[HOA_AI_REG_MAX];
static pthread_mutex_t g_hoa_ai_mu = PTHREAD_MUTEX_INITIALIZER;

static void hoa_ai_register(struct hoa_addrinfo_musl *ai)
{
    pthread_mutex_lock(&g_hoa_ai_mu);
    for (int i = 0; i < HOA_AI_REG_MAX; i++) {
        if (!g_hoa_ai[i]) { g_hoa_ai[i] = ai; break; }
    }
    pthread_mutex_unlock(&g_hoa_ai_mu);
}

static int hoa_ai_unregister(struct hoa_addrinfo_musl *ai)
{
    int found = 0;
    pthread_mutex_lock(&g_hoa_ai_mu);
    for (int i = 0; i < HOA_AI_REG_MAX; i++) {
        if (g_hoa_ai[i] == ai) { g_hoa_ai[i] = NULL; found = 1; break; }
    }
    pthread_mutex_unlock(&g_hoa_ai_mu);
    return found;
}

static struct hoa_addrinfo_musl *make_addrinfo_a(uint32_t ip, const char *port)
{
    struct hoa_addrinfo_musl *ai =
        (struct hoa_addrinfo_musl *)calloc(1, sizeof(*ai));
    if (!ai) return NULL;
    struct sockaddr_in *sa = (struct sockaddr_in *)calloc(1, sizeof(*sa));
    if (!sa) { free(ai); return NULL; }
    sa->sin_family = AF_INET;
    sa->sin_addr.s_addr = ip;
    if (port) {
        sa->sin_port = htons((uint16_t)atoi(port));
    }
    ai->ai_family = AF_INET;
    ai->ai_socktype = SOCK_STREAM;
    ai->ai_protocol = 0;
    ai->ai_addrlen = sizeof(*sa);
    ai->ai_addr = (struct sockaddr *)sa;
    ai->ai_canonname = NULL;
    ai->ai_next = NULL;
    hoa_ai_register(ai);
    return ai;
}

/* Copy a bionic-layout addrinfo chain into musl layout. */
static struct hoa_addrinfo_musl *translate_bionic_ai(const struct addrinfo *b)
{
    struct hoa_addrinfo_musl *head = NULL, *tail = NULL;
    for (const struct addrinfo *p = b; p; p = p->ai_next) {
        struct hoa_addrinfo_musl *m =
            (struct hoa_addrinfo_musl *)calloc(1, sizeof(*m));
        if (!m) break;
        m->ai_flags = p->ai_flags;
        m->ai_family = p->ai_family;
        m->ai_socktype = p->ai_socktype;
        m->ai_protocol = p->ai_protocol;
        m->ai_addrlen = p->ai_addrlen;
        if (p->ai_addr && p->ai_addrlen) {
            m->ai_addr = (struct sockaddr *)malloc(p->ai_addrlen);
            if (m->ai_addr) memcpy(m->ai_addr, p->ai_addr, p->ai_addrlen);
        }
        if (!head) head = m; else tail->ai_next = m;
        tail = m;
    }
    if (head) hoa_ai_register(head);
    return head;
}

int getaddrinfo(const char *node, const char *service,
                const struct addrinfo *hints, struct addrinfo **res)
{
    resolve_bionic();
    int rc = EAI_FAIL;
    int hint_family = AF_UNSPEC;
    if (hints) {
        /* ai_family is the 2nd int in both musl and bionic layouts */
        hint_family = ((const int *)hints)[1];
    }
    if (bionic_getaddrinfo) {
        struct addrinfo *bres = NULL;
        rc = bionic_getaddrinfo(node, service, hints, &bres);
        if (rc == 0 && bres) {
            struct hoa_addrinfo_musl *m = translate_bionic_ai(bres);
            if (bionic_freeaddrinfo) bionic_freeaddrinfo(bres);
            if (m) {
                if (res) *res = (struct addrinfo *)m;
                else freeaddrinfo((struct addrinfo *)m);
                return 0;
            }
            return EAI_MEMORY;
        }
        if (bres && bionic_freeaddrinfo) bionic_freeaddrinfo(bres);
    }
    {
        uintptr_t tp = 0;
        __asm__ __volatile__("mrs %0, tpidr_el0" : "=r"(tp));
        LOGD("bionic getaddrinfo(%s) rc=%d tp=%p", node ? node : "(null)", rc, (void*)tp);
    }
    /* Fallback: numeric address? */
    if (node && res) {
        struct in_addr a;
        if (inet_pton(AF_INET, node, &a) == 1) {
            struct hoa_addrinfo_musl *ai = make_addrinfo_a(a.s_addr, service);
            if (ai) { *res = (struct addrinfo *)ai; return 0; }
        }
    }
    /* Fallback: UDP DNS */
    if (node && res && (hint_family == AF_UNSPEC || hint_family == AF_INET)) {
        uint32_t ip = fallback_resolve(node);
        if (ip) {
            struct hoa_addrinfo_musl *ai = make_addrinfo_a(ip, service);
            if (ai) {
                *res = (struct addrinfo *)ai;
                LOGD("fallback resolved %s", node);
                return 0;
            }
        }
    }
    return rc;
}

void freeaddrinfo(struct addrinfo *res)
{
    resolve_bionic();
    if (!res) return;
    if (hoa_ai_unregister((struct hoa_addrinfo_musl *)res)) {
        struct hoa_addrinfo_musl *m = (struct hoa_addrinfo_musl *)res;
        while (m) {
            struct hoa_addrinfo_musl *nx = m->ai_next;
            free(m->ai_addr);
            free(m);
            m = nx;
        }
        return;
    }
    if (bionic_freeaddrinfo) bionic_freeaddrinfo(res);
}

/* gethostbyname: forward to bionic; on failure use the same UDP fallback. */
struct hostent *gethostbyname(const char *name)
{
    resolve_bionic();
    if (bionic_gethostbyname) {
        struct hostent *h = bionic_gethostbyname(name);
        if (h) return h;
    }
    static struct hostent he;
    static char he_name[256];
    static char *he_aliases[1] = { NULL };
    static char *he_addr_list[2] = { NULL, NULL };
    static struct in_addr he_addr;
    if (!name) return NULL;
    uint32_t ip = 0;
    struct in_addr a;
    if (inet_pton(AF_INET, name, &a) == 1)
        ip = a.s_addr;
    else
        ip = fallback_resolve(name);
    if (!ip) return NULL;
    snprintf(he_name, sizeof(he_name), "%s", name);
    he.h_name = he_name;
    he.h_aliases = he_aliases;
    he.h_addrtype = AF_INET;
    he.h_length = 4;
    he_addr.s_addr = ip;
    he_addr_list[0] = (char *)&he_addr;
    he.h_addr_list = he_addr_list;
    return &he;
}


