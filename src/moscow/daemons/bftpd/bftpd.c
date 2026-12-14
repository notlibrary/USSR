/* Best File Transfer Protocol Daemon. Explicit FTPS, one private directory,
 * one authenticated operator, one passive data socket at a time. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../credentials.h"

#ifndef BFTPD_ETC
#define BFTPD_ETC "/etc"
#endif
#ifndef BFTPD_ROOT
#define BFTPD_ROOT "/ftp"
#endif
#define MAX_UPLOAD (16U * 1024 * 1024)

struct session {
    SSL_CTX *ctx;
    SSL *control;
    int fd, listener;
    struct in_addr peer;
    unsigned char id[32];
};

static int listen_on(unsigned port)
{
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port)};
#ifdef BFTPD_LOOPBACK
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
#endif
    int fd = socket(AF_INET, SOCK_STREAM, 0), on = 1;
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (!bind(fd, (struct sockaddr *)&addr, sizeof addr) && !listen(fd, 4)) return fd;
    close(fd);
    return -1;
}

static int ready(int fd, short events)
{
    struct pollfd p = {.fd = fd, .events = events};
    return poll(&p, 1, 60000) > 0 && (p.revents & events);
}

static int retry(SSL *ssl, int error)
{
    if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE) return 0;
    return ready(SSL_get_fd(ssl), error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT);
}

static SSL *handshake(struct session *s, int fd, int data)
{
    SSL *ssl = SSL_new(s->ctx);
    if (!ssl || fcntl(fd, F_SETFL, O_NONBLOCK) < 0 || !SSL_set_fd(ssl, fd) ||
        !SSL_set_session_id_context(ssl, s->id, sizeof s->id)) goto fail;
    for (;;) {
        ERR_clear_error();
        int n = SSL_accept(ssl);
        if (n == 1) break;
        if (!retry(ssl, SSL_get_error(ssl, n))) goto fail;
    }
    /* Only a ticket/session from this control login may carry its files. */
    if (!data || SSL_session_reused(ssl)) return ssl;
fail:
    SSL_free(ssl);
    return NULL;
}

static int receive(SSL *ssl, void *buf, int size)
{
    for (;;) {
        ERR_clear_error();
        int n = SSL_read(ssl, buf, size);
        if (n > 0) return n;
        int error = SSL_get_error(ssl, n);
        if (error == SSL_ERROR_ZERO_RETURN) return 0; /* authenticated close_notify */
        if (!retry(ssl, error)) return -1;
    }
}

static int output(SSL *ssl, const char *buf, int size)
{
    while (size) {
        ERR_clear_error();
        int n = SSL_write(ssl, buf, size);
        if (n > 0) { buf += n; size -= n; }
        else if (!retry(ssl, SSL_get_error(ssl, n))) return -1;
    }
    return 0;
}

static int reply(struct session *s, const char *msg)
{
    size_t n = strlen(msg);
    if (s->control) return output(s->control, msg, (int)n);
    return send(s->fd, msg, n, 0) == (ssize_t)n ? 0 : -1;
}

static int line(struct session *s, char *buf, size_t size)
{
    for (size_t i = 0; i < size; ++i) {
        int n = s->control ? receive(s->control, buf+i, 1) :
                ready(s->fd, POLLIN) ? (int)recv(s->fd, buf+i, 1, 0) : -1;
        if (n != 1 || !buf[i]) return -1;
        if (buf[i] == '\n') {
            if (i && buf[i-1] == '\r') --i;
            buf[i] = 0;
            return strchr(buf, '\r') ? -1 : 0;
        }
    }
    return -1;
}

/* Only single visible leaf names inside the administrator-owned root. */
static int safe(const char *name)
{
    if (!*name || *name == '.' || strlen(name) > 200) return 0;
    for (; *name; ++name)
        if ((unsigned char)*name < 32 || *name == 127 || strchr("/\\:", *name)) return 0;
    return 1;
}

static int listing(SSL *ssl, const char *cmd)
{
    DIR *dir = opendir(".");
    if (!dir) return -1;
    int rc = 0;
    struct dirent *e;
    while ((e = readdir(dir))) {
        struct stat st;
        if (!safe(e->d_name) || lstat(e->d_name, &st) || !S_ISREG(st.st_mode)) continue;
        char buf[512];
        int n;
        if (!strcasecmp(cmd, "NLST"))
            n = snprintf(buf, sizeof buf, "%s\r\n", e->d_name);
        else if (!strcasecmp(cmd, "MLSD"))
            n = snprintf(buf, sizeof buf, "type=file;size=%lld; %s\r\n",
                         (long long)st.st_size, e->d_name);
        else {
            char stamp[32];
            struct tm *tm = gmtime(&st.st_mtime);
            if (!tm || !strftime(stamp, sizeof stamp, "%b %d %Y", tm)) continue;
            n = snprintf(buf, sizeof buf, "-rw------- 1 ftp ftp %lld %s %s\r\n",
                         (long long)st.st_size, stamp, e->d_name);
        }
        if (n < 0 || n >= (int)sizeof buf || output(ssl, buf, n)) { rc = -1; break; }
    }
    closedir(dir);
    return rc;
}

static int transfer(SSL *ssl, const char *cmd, const char *name)
{
    int upload = !strcasecmp(cmd, "STOR");
    if (!upload && strcasecmp(cmd, "RETR")) return listing(ssl, cmd);
    char tmp[] = ".upload-XXXXXX", buf[8192];
    int fd = upload ? mkstemp(tmp) : open(name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    int failed = fstat(fd, &st) || !S_ISREG(st.st_mode);
    unsigned total = 0;
    while (!failed) {
        int n = upload ? receive(ssl, buf, sizeof buf) : (int)read(fd, buf, sizeof buf);
        if (!n) break;
        if (n < 0) { failed = 1; break; }
        if (!upload) { failed = output(ssl, buf, n); continue; }
        total += (unsigned)n;
        if (total > MAX_UPLOAD) { failed = 1; break; }
        for (int i = 0; i < n;) {
            ssize_t written = write(fd, buf+i, n-i);
            if (written <= 0) { failed = 1; break; }
            i += (int)written;
        }
    }
    if (upload && fsync(fd)) failed = 1;
    if (close(fd)) failed = 1;
    if (upload && (failed || rename(tmp, name))) { unlink(tmp); return -1; }
    return failed;
}

static void passive_close(struct session *s)
{
    if (s->listener >= 0) close(s->listener);
    s->listener = -1;
}

static int data_command(struct session *s, const char *cmd, const char *name)
{
    if (s->listener < 0) return reply(s, "425 Use EPSV or PASV first\r\n");
    if (reply(s, "150 Opening protected data connection\r\n")) return -1;
    struct sockaddr_in peer;
    socklen_t len = sizeof peer;
    int fd = ready(s->listener, POLLIN) ?
             accept(s->listener, (struct sockaddr *)&peer, &len) : -1;
    passive_close(s);
    SSL *data = fd >= 0 && peer.sin_addr.s_addr == s->peer.s_addr ?
                handshake(s, fd, 1) : NULL;
    if (!data) {
        if (fd >= 0) close(fd);
        return reply(s, "425 Resume control TLS session on data connection\r\n");
    }
    int failed = transfer(data, cmd, name);
    SSL_shutdown(data);
    SSL_free(data);
    close(fd);
    return reply(s, failed ? "426 Transfer failed\r\n" : "226 Transfer complete\r\n");
}

static void serve(struct session *s, const struct config *cfg)
{
    char buf[1100], user[65] = "", msg[160];
    int logged = 0, failures = 0, pbsz = 0, private = 0;
    if (RAND_bytes(s->id, sizeof s->id) != 1 ||
        reply(s, "220 Moscow bftpd ready, AUTH TLS required\r\n")) return;
    while (!line(s, buf, sizeof buf)) {
        char *arg = strchr(buf, ' ');
        if (arg) *arg++ = 0;
        else arg = buf + strlen(buf);
        const char *name = *arg == '/' ? arg + 1 : arg;
        const char *answer = "502 Command unsupported\r\n";
        if (!strcasecmp(buf, "QUIT")) { reply(s, "221 Goodbye\r\n"); break; }
        if (!strcasecmp(buf, "FEAT"))
            answer = "211-Features\r\n AUTH TLS\r\n PBSZ\r\n PROT\r\n EPSV\r\n SIZE\r\n MLST type*;size*;\r\n UTF8\r\n211 End\r\n";
        else if (!s->control) {
            if (!strcasecmp(buf, "AUTH") && !strcasecmp(arg, "TLS")) {
                if (reply(s, "234 Begin TLS\r\n")) break;
                s->control = handshake(s, s->fd, 0);
                if (!s->control) break;
                continue;
            }
            answer = "534 Use AUTH TLS first\r\n";
        } else if (!strcasecmp(buf, "PBSZ") && !strcmp(arg, "0")) {
            pbsz = 1;
            answer = "200 PBSZ 0\r\n";
        } else if (!strcasecmp(buf, "PROT")) {
            private = pbsz && !strcasecmp(arg, "P");
            answer = private ? "200 Protection private\r\n" : "536 Require PBSZ 0 and PROT P\r\n";
        } else if (!strcasecmp(buf, "USER") && !logged) {
            if (!*arg || strlen(arg) >= sizeof user) break;
            strcpy(user, arg);
            answer = "331 Password required\r\n";
        } else if (!strcasecmp(buf, "PASS") && !logged && *user) {
            logged = password_ok(cfg, user, arg);
            OPENSSL_cleanse(buf, sizeof buf);
            if (!logged && ++failures >= 3) { reply(s, "421 Login failed\r\n"); break; }
            answer = logged ? "230 Logged in\r\n" : "530 Login failed\r\n";
        } else if (!logged) answer = "530 Login required\r\n";
        else if (!strcasecmp(buf, "PWD")) answer = "257 \"/\"\r\n";
        else if (!strcasecmp(buf, "SYST")) answer = "215 UNIX Type: L8\r\n";
        else if (!strcasecmp(buf, "CWD"))
            answer = (!strcmp(arg,"/") || !strcmp(arg,".")) ? "250 Directory selected\r\n" : "550 No such directory\r\n";
        else if (!strcasecmp(buf, "NOOP") || (!strcasecmp(buf, "OPTS") && !strcasecmp(arg, "UTF8 ON")) ||
                 (!strcasecmp(buf,"TYPE") && (!strcasecmp(arg,"I") || !strcasecmp(arg,"A"))))
            answer = "200 OK\r\n";
        else if (!strcasecmp(buf, "SIZE")) {
            struct stat st;
            answer = "550 File unavailable\r\n";
            if (safe(name) && !lstat(name, &st) && S_ISREG(st.st_mode)) {
                snprintf(msg, sizeof msg, "213 %lld\r\n", (long long)st.st_size);
                answer = msg;
            }
        } else if (!private) answer = "536 Require protected data\r\n";
        else if (!strcasecmp(buf, "EPSV") || !strcasecmp(buf, "PASV")) {
            passive_close(s);
            unsigned p = cfg->port + 1;
            s->listener = listen_on(p);
            answer = "425 Passive port unavailable\r\n";
            if (s->listener >= 0) {
                if (!strcasecmp(buf, "EPSV")) {
                    snprintf(msg, sizeof msg, "229 Entering Extended Passive Mode (|||%u|)\r\n", p);
                } else {
                    struct sockaddr_in local;
                    socklen_t len = sizeof local;
                    if (getsockname(s->fd, (struct sockaddr *)&local, &len)) break;
                    unsigned ip = ntohl(local.sin_addr.s_addr);
                    snprintf(msg, sizeof msg, "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)\r\n",
                             ip>>24, (ip>>16)&255, (ip>>8)&255, ip&255, p>>8, p&255);
                }
                answer = msg;
            }
        } else if (!strcasecmp(buf,"LIST") || !strcasecmp(buf,"NLST") || !strcasecmp(buf,"MLSD") ||
                   !strcasecmp(buf,"STOR") || !strcasecmp(buf,"RETR")) {
            if ((!strcasecmp(buf,"STOR") || !strcasecmp(buf,"RETR")) && !safe(name)) {
                passive_close(s);
                answer = "550 Invalid file name\r\n";
            } else {
                if (data_command(s, buf, name)) break;
                continue;
            }
        }
        if (reply(s, answer)) break;
    }
    OPENSSL_cleanse(buf, sizeof buf);
    passive_close(s);
    if (s->control) { SSL_shutdown(s->control); SSL_free(s->control); }
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    struct config cfg;
    if (config_load(&cfg, BFTPD_ETC "/bftpd.conf") || cfg.port >= 65535 ||
        chdir(BFTPD_ROOT) || seed_random()) {
        fputs("bftpd: check configuration, transfer directory and RDRAND\n", stderr);
        return 1;
    }
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx || !SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) ||
        !SSL_CTX_use_certificate_chain_file(ctx, BFTPD_ETC "/bftpd.crt") ||
        !SSL_CTX_use_PrivateKey_file(ctx, BFTPD_ETC "/bftpd.key", SSL_FILETYPE_PEM) ||
        !SSL_CTX_check_private_key(ctx)) {
        fputs("bftpd: cannot load TLS certificate and key\n", stderr);
        SSL_CTX_free(ctx);
        return 1;
    }
    int server = listen_on(cfg.port);
    if (server < 0) { perror("bftpd: listen"); SSL_CTX_free(ctx); return 1; }
    for (;;) {
        struct sockaddr_in peer;
        socklen_t len = sizeof peer;
        int fd = accept(server, (struct sockaddr *)&peer, &len);
        if (fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        struct session s = {.ctx = ctx, .fd = fd, .peer = peer.sin_addr, .listener = -1};
        serve(&s, &cfg);
        close(fd);
    }
    close(server);
    SSL_CTX_free(ctx);
    return 1;
}
