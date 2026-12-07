/* Moscow's inbound SMTP transport. Mailboxes are separate from OS accounts. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CONFIG "/etc/smtpd.conf"
#define MAIL_ROOT "/var/mail"
#define MESSAGE_LIMIT (256 * 1024)
#define RECIPIENT_LIMIT 100
#define MAILBOX_LIMIT 256

struct config {
    char domain[254];
    char mailbox[MAILBOX_LIMIT][65];
    size_t count;
    unsigned port;
};

struct connection {
    int fd;
    char buffer[2048];
    size_t head, end;
    time_t deadline;
};

struct transaction {
    char sender[255];
    size_t recipients[RECIPIENT_LIMIT];
    size_t count;
    int have_sender;
};

static int alnum_ascii(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9');
}

static int hostname(const char *name)
{
    size_t label = 0;
    for (const char *p = name; *p; ++p) {
        if (*p == '.') {
            if (!label || p[-1] == '-') return 0;
            label = 0;
        } else {
            if (!alnum_ascii(*p) && (*p != '-' || !label)) return 0;
            if (++label > 63) return 0;
        }
    }
    return label && name[strlen(name) - 1] != '-';
}

static int localpart(const char *name)
{
    size_t size = strlen(name);
    if (!size || size > 64 || name[0] == '.' || name[size - 1] == '.' ||
        strstr(name, "..")) return 0;
    for (; *name; ++name)
        if (!alnum_ascii(*name) && !strchr("._+-", *name)) return 0;
    return 1;
}

static int load_config(struct config *cfg)
{
    FILE *file = fopen(CONFIG, "r");
    if (!file) return -1;
    char line[512], word[254], extra;
    int status = -1;
    while (fgets(line, sizeof line, file)) {
        if (!strchr(line, '\n') && !feof(file)) goto done;
        char *comment = strchr(line, '#');
        if (comment) *comment = '\0';
        if (line[strspn(line, " \t\r\n")] == '\0') continue;
        if (!cfg->port) {
            if (sscanf(line, "%253s %5u %c", cfg->domain, &cfg->port, &extra) != 2 ||
                !hostname(cfg->domain) || cfg->port == 0 || cfg->port > 65535)
                goto done;
        } else {
            if (sscanf(line, "%253s %c", word, &extra) != 1 ||
                !localpart(word) || cfg->count == MAILBOX_LIMIT) goto done;
            for (size_t i = 0; i < cfg->count; ++i)
                if (strcasecmp(cfg->mailbox[i], word) == 0) goto done;
            strcpy(cfg->mailbox[cfg->count++], word);
        }
    }
    if (!ferror(file) && cfg->count) status = 0;
done:
    fclose(file);
    return status;
}

static time_t monotonic_seconds(void)
{
    struct timespec now;
    return clock_gettime(CLOCK_MONOTONIC, &now) == 0 ? now.tv_sec : 0;
}

static int sendall(int fd, const char *data, size_t size)
{
    while (size) {
        ssize_t n = send(fd, data, size, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        data += n;
        size -= (size_t)n;
    }
    return 0;
}

static int reply(struct connection *conn, const char *format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    int len = vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return len < 0 || (size_t)len >= sizeof text ? -1 : sendall(conn->fd, text, len);
}

/* Read exactly one CRLF-terminated line. Reject bare CR/LF and NUL. */
static int read_line(struct connection *conn, char *line, size_t capacity)
{
    size_t used = 0;
    for (;;) {
        if (conn->head == conn->end) {
            if (monotonic_seconds() >= conn->deadline) return -1;
            struct pollfd pfd = {.fd = conn->fd, .events = POLLIN};
            int ready = poll(&pfd, 1, 30000);
            if (ready < 0 && errno == EINTR) continue;
            if (ready <= 0) return -1;
            ssize_t n = recv(conn->fd, conn->buffer, sizeof conn->buffer, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return -1;
            conn->head = 0;
            conn->end = (size_t)n;
        }
        unsigned char ch = (unsigned char)conn->buffer[conn->head++];
        if (ch == '\n') {
            if (!used || line[used - 1] != '\r') return -2;
            line[used - 1] = '\0';
            return (int)used - 1;
        }
        if (ch == 0 || (used && line[used - 1] == '\r') || used == capacity - 1)
            return -2;
        line[used++] = (char)ch;
    }
}

static int prepare_mailbox(const char *mailbox)
{
    static const char *folders[] = {"", "/tmp", "/new", "/cur"};
    char path[128];
    for (size_t i = 0; i < sizeof folders / sizeof folders[0]; ++i) {
        snprintf(path, sizeof path, MAIL_ROOT "/%s%s", mailbox, folders[i]);
        struct stat info;
        if (mkdir(path, 0700) < 0 &&
            (errno != EEXIST || stat(path, &info) < 0 || !S_ISDIR(info.st_mode)))
            return -1;
    }
    return 0;
}

static int private_mail_root(void)
{
    if (mkdir("/var", 0755) < 0 && errno != EEXIST) return -1;
    if (mkdir(MAIL_ROOT, 0700) < 0 && errno != EEXIST) return -1;
    struct stat info;
    if (stat(MAIL_ROOT, &info) < 0) return -1;
    if (!S_ISDIR(info.st_mode) || (info.st_mode & 077)) {
        errno = EACCES;
        return -1;
    }
    return 0;
}

static int writeall(int fd, const char *bytes, size_t count)
{
    while (count) {
        ssize_t n = write(fd, bytes, count);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        bytes += n;
        count -= (size_t)n;
    }
    return 0;
}

static int deliver(const struct config *cfg, const struct transaction *tx,
                   const char *body, size_t size, const char *peer)
{
    static unsigned sequence;
    struct delivery { char temp[160], final[160]; };
    struct delivery paths[RECIPIENT_LIMIT];
    size_t staged = 0, delivered = 0;
    time_t now = time(NULL);
    char date[80];
    struct tm *utc = gmtime(&now);
    if (!utc || !strftime(date, sizeof date, "%a, %d %b %Y %H:%M:%S +0000", utc))
        return -1;

    for (; staged < tx->count; ++staged) {
        const char *mailbox = cfg->mailbox[tx->recipients[staged]];
        struct delivery *path = &paths[staged];
        int fd = -1;
        for (int tries = 0; tries < 100; ++tries) {
            unsigned serial = ++sequence;
            snprintf(path->temp, sizeof path->temp, MAIL_ROOT "/%s/tmp/%lld.%u",
                     mailbox, (long long)now, serial);
            snprintf(path->final, sizeof path->final, MAIL_ROOT "/%s/new/%lld.%u",
                     mailbox, (long long)now, serial);
            if (access(path->final, F_OK) == 0) continue;
            fd = open(path->temp, O_WRONLY | O_CREAT | O_EXCL, 0600);
            if (fd >= 0 || errno != EEXIST) break;
        }
        if (fd < 0) goto failed;
        char trace[1200];
        int n = snprintf(trace, sizeof trace,
                         "Return-Path: <%s>\r\nReceived: from [%s] by %s with SMTP;\r\n\t%s\r\n",
                         tx->sender, peer, cfg->domain, date);
        int ok = n >= 0 && (size_t)n < sizeof trace &&
                 writeall(fd, trace, (size_t)n) == 0 && writeall(fd, body, size) == 0 &&
                 fsync(fd) == 0;
        if (close(fd) < 0 || !ok) {
            unlink(path->temp);
            goto failed;
        }
    }
    for (; delivered < staged; ++delivered)
        if (rename(paths[delivered].temp, paths[delivered].final) < 0) goto failed;
    return 0;

failed:
    for (size_t i = 0; i < delivered; ++i) unlink(paths[i].final);
    for (size_t i = delivered; i < staged; ++i) unlink(paths[i].temp);
    return -1;
}

static int receive_data(struct connection *conn, const struct config *cfg,
                        const struct transaction *tx, const char *peer)
{
    char *body = malloc(MESSAGE_LIMIT);
    if (!body) return reply(conn, "451 4.3.0 Insufficient memory\r\n");
    if (reply(conn, "354 End with <CRLF>.<CRLF>\r\n") < 0) {
        free(body);
        return -1;
    }
    char line[1001];
    size_t used = 0;
    int oversized = 0;
    for (;;) {
        int n = read_line(conn, line, sizeof line);
        if (n < 0) {
            if (n == -2) reply(conn, "554 5.6.0 Invalid message line\r\n");
            free(body);
            return -1;
        }
        if (!strcmp(line, ".")) break;
        const char *data = line;
        if (line[0] == '.') { ++data; --n; }
        if (n > 998) {
            reply(conn, "554 5.6.0 Message line too long\r\n");
            free(body);
            return -1;
        }
        if (used + (size_t)n + 2 > MESSAGE_LIMIT) oversized = 1;
        if (!oversized) {
            memcpy(body + used, data, (size_t)n);
            used += (size_t)n;
            body[used++] = '\r';
            body[used++] = '\n';
        }
    }
    int result;
    if (oversized) result = reply(conn, "552 5.3.4 Message too large\r\n");
    else if (deliver(cfg, tx, body, used, peer) < 0)
        result = reply(conn, "451 4.3.0 Local delivery failed\r\n");
    else result = reply(conn, "250 2.0.0 Delivered\r\n");
    free(body);
    return result;
}

static char *path_arg(char *arg, const char *prefix, char **tail)
{
    size_t len = strlen(prefix);
    if (strncasecmp(arg, prefix, len)) return NULL;
    arg += len;
    while (*arg == ' ') ++arg;
    if (*arg++ != '<') return NULL;
    char *end = strchr(arg, '>');
    if (!end || end - arg > 254 || (end[1] && end[1] != ' ')) return NULL;
    *end = '\0';
    *tail = end + 1;
    return arg;
}

static int valid_sender(char *sender)
{
    for (const char *p = sender; *p; ++p)
        if ((unsigned char)*p <= 32 || (unsigned char)*p >= 127 || *p == '<') return 0;
    return 1;
}

static int mail_options(char *tail)
{
    char *save = NULL;
    for (char *opt = strtok_r(tail, " ", &save); opt; opt = strtok_r(NULL, " ", &save)) {
        if (!strncasecmp(opt, "SIZE=", 5)) {
            char *end;
            if (opt[5] < '0' || opt[5] > '9') return 555;
            unsigned long n = strtoul(opt + 5, &end, 10);
            if (*end) return 555;
            if (n > MESSAGE_LIMIT) return 552;
        } else if (strcasecmp(opt, "BODY=7BIT") && strcasecmp(opt, "BODY=8BITMIME"))
            return 555;
    }
    return 0;
}

static int recipient(const struct config *cfg, char *path)
{
    char *at = strrchr(path, '@');
    if (at) {
        *at++ = '\0';
        if (strcasecmp(at, cfg->domain)) return -1;
    } else if (strcasecmp(path, "postmaster")) return -1;
    for (size_t i = 0; i < cfg->count; ++i)
        if (!strcasecmp(path, cfg->mailbox[i])) return (int)i;
    if (!strcasecmp(path, "postmaster")) return 0;
    return -1;
}

static void serve(int fd, const struct config *cfg, const char *peer)
{
    struct connection conn = {.fd = fd, .deadline = monotonic_seconds() + 300};
    struct transaction tx = {0};
    int hello = 0;
    if (reply(&conn, "220 %s ESMTP Moscow\r\n", cfg->domain) < 0) return;
    char line[512];
    for (;;) {
        int n = read_line(&conn, line, sizeof line);
        if (n < 0) {
            if (n == -2) reply(&conn, "500 5.5.2 Invalid command line\r\n");
            return;
        }
        char *arg = strchr(line, ' ');
        if (arg) {
            *arg++ = '\0';
            while (*arg == ' ') ++arg;
        } else arg = line + n;
        int rc;
        if (!strcasecmp(line, "QUIT")) {
            reply(&conn, "221 2.0.0 Bye\r\n");
            return;
        } else if ((!strcasecmp(line, "EHLO") || !strcasecmp(line, "HELO")) && *arg) {
            hello = 1;
            memset(&tx, 0, sizeof tx);
            if (!strcasecmp(line, "EHLO"))
                rc = reply(&conn, "250-%s\r\n250-SIZE %d\r\n250 8BITMIME\r\n",
                           cfg->domain, MESSAGE_LIMIT);
            else rc = reply(&conn, "250 %s\r\n", cfg->domain);
        } else if (!strcasecmp(line, "NOOP")) {
            rc = reply(&conn, "250 2.0.0 OK\r\n");
        } else if (!strcasecmp(line, "RSET")) {
            memset(&tx, 0, sizeof tx);
            rc = reply(&conn, "250 2.0.0 Reset\r\n");
        } else if (!strcasecmp(line, "MAIL")) {
            char *tail;
            char *from = path_arg(arg, "FROM:", &tail);
            int options = from ? mail_options(tail) : 0;
            if (!hello || tx.have_sender) rc = reply(&conn, "503 5.5.1 Bad sequence\r\n");
            else if (!from || !valid_sender(from)) rc = reply(&conn, "501 5.1.7 Invalid sender\r\n");
            else if (options == 552) rc = reply(&conn, "552 5.3.4 Message too large\r\n");
            else if (options) rc = reply(&conn, "555 5.5.4 Unsupported parameter\r\n");
            else {
                strcpy(tx.sender, from);
                tx.have_sender = 1;
                rc = reply(&conn, "250 2.1.0 Sender OK\r\n");
            }
        } else if (!strcasecmp(line, "RCPT")) {
            char *tail;
            char *to = path_arg(arg, "TO:", &tail);
            if (!tx.have_sender) rc = reply(&conn, "503 5.5.1 Send MAIL first\r\n");
            else if (!to || *tail) rc = reply(&conn, "501 5.1.3 Invalid recipient\r\n");
            else {
                int index = recipient(cfg, to);
                if (index < 0) rc = reply(&conn, "550 5.1.1 Recipient unavailable\r\n");
                else {
                    size_t i = 0;
                    while (i < tx.count && tx.recipients[i] != (size_t)index) ++i;
                    if (i == RECIPIENT_LIMIT) rc = reply(&conn, "452 4.5.3 Too many recipients\r\n");
                    else {
                        if (i == tx.count) tx.recipients[tx.count++] = (size_t)index;
                        rc = reply(&conn, "250 2.1.5 Recipient OK\r\n");
                    }
                }
            }
        } else if (!strcasecmp(line, "DATA") && !*arg) {
            if (!tx.count) rc = reply(&conn, "503 5.5.1 Send RCPT first\r\n");
            else {
                rc = receive_data(&conn, cfg, &tx, peer);
                memset(&tx, 0, sizeof tx);
            }
        } else rc = reply(&conn, "502 5.5.1 Command not implemented\r\n");
        if (rc < 0) return;
    }
}

int main(void)
{
    static struct config cfg;
    if (load_config(&cfg) < 0) {
        fputs("smtpd: configure domain, port and mailboxes in " CONFIG "\n", stderr);
        return 1;
    }
    if (private_mail_root() < 0) {
        perror("smtpd: mail root");
        return 1;
    }
    for (size_t i = 0; i < cfg.count; ++i) {
        if (prepare_mailbox(cfg.mailbox[i]) < 0) {
            perror("smtpd: mailbox");
            return 1;
        }
    }
    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(cfg.port)};
    if (server < 0 || bind(server, (struct sockaddr *)&address, sizeof address) < 0 ||
        listen(server, 8) < 0) {
        perror("smtpd: listen");
        return 1;
    }
    printf("smtpd: serving %s on TCP %u\n", cfg.domain, cfg.port);
    fflush(stdout);
    for (;;) {
        struct sockaddr_in remote;
        socklen_t length = sizeof remote;
        int client = accept(server, (struct sockaddr *)&remote, &length);
        if (client < 0) {
            if (errno == EINTR) continue;
            perror("smtpd: accept");
            break;
        }
        char peer[INET_ADDRSTRLEN];
        const char *ip = inet_ntop(AF_INET, &remote.sin_addr, peer, sizeof peer);
        serve(client, &cfg, ip ? ip : "unknown");
        close(client);
    }
    close(server);
    return 1;
}
