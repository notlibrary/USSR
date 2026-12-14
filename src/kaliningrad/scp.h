/* Single regular file SCP. Each backend supplies a blocking SSH channel.
 * The receiver uses only the caller's destination, never the wire name. */
#ifndef KAL_SCP_H
#define KAL_SCP_H
#include <fcntl.h>
#include <sys/stat.h>
#include <stdint.h>
#include <ctype.h>

struct scp_io {
    void *channel;
    int (*read)(void *, char *, size_t);
    int (*write)(void *, const char *, size_t);
};

static int scp_bytes(struct scp_io *io, char *buf, size_t len, int send)
{
    while (len) {
        int n = send ? io->write(io->channel, buf, len) : io->read(io->channel, buf, len);
        if (n <= 0) return -1;
        buf += n;
        len -= n;
    }
    return 0;
}

static int scp_ack(struct scp_io *io, int send)
{
    char status = 0;
    return scp_bytes(io, &status, 1, send) || status != 0;
}

static int scp_path(const char *path)
{
    if (path[0] != '/' || !path[1] || strlen(path) > 900 ||
        path[strlen(path)-1] == '/' || strstr(path, "//") ||
        strstr(path, "/../") || strstr(path, "/./")) return 0;
    const char *name = strrchr(path, '/') + 1;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return 0;
    for (; *path; ++path)
        if (!isalnum((unsigned char)*path) && !strchr("/_.-", *path)) return 0;
    return 1;
}

static int scp_send_file(struct scp_io *io, const char *path)
{
    struct stat st;
    char buf[8192];
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    if (!*name || strpbrk(name, "\r\n") || strlen(name) > 255) return 1;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 1;
    int rc = 1;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        scp_ack(io, 0)) goto done;
    int n = snprintf(buf, sizeof buf, "C0600 %lld %s\n", (long long)st.st_size, name);
    if (n <= 0 || scp_bytes(io, buf, n, 1) || scp_ack(io, 0)) goto done;
    for (off_t left = st.st_size; left > 0;) {
        ssize_t size = read(fd, buf, left < (off_t)sizeof buf ? (size_t)left : sizeof buf);
        if (size <= 0 || scp_bytes(io, buf, size, 1)) goto done;
        left -= size;
    }
    rc = scp_ack(io, 1) || scp_ack(io, 0);
done:
    close(fd);
    return rc;
}

static int scp_receive_file(struct scp_io *io, const char *path)
{
    char buf[8192], tmp[1024];
    if (scp_ack(io, 1)) return 1;
    size_t i = 0;
    for (;;) {
        if (i >= 512 || scp_bytes(io, buf+i, 1, 0) || !buf[i]) return 1;
        if (buf[i] == '\n') break;
        ++i;
    }
    buf[i] = 0;
    if (i < 9 || buf[0] != 'C' || strspn(buf+1, "01234567") != 4 ||
        buf[5] != ' ' || !isdigit((unsigned char)buf[6])) return 1;
    char *end;
    errno = 0;
    unsigned long long left = strtoull(buf+6, &end, 10);
    if (errno || *end != ' ' || !end[1] || strchr(end+1, '/') ||
        !strcmp(end+1, "..") || !strcmp(end+1, ".")) return 1;

    if (snprintf(tmp, sizeof tmp, "%s.part.XXXXXX", path) >= (int)sizeof tmp) return 1;
    int fd = mkstemp(tmp);
    if (fd < 0) return 1;
    int failed = scp_ack(io, 1);
    while (left && !failed) {
        size_t size = left < sizeof buf ? (size_t)left : sizeof buf;
        if (scp_bytes(io, buf, size, 0)) { failed = 1; break; }
        for (size_t offset = 0; offset < size;) {
            ssize_t n = write(fd, buf+offset, size-offset);
            if (n <= 0) { failed = 1; break; }
            offset += (size_t)n;
        }
        left -= size;
    }
    failed = failed || scp_ack(io, 0) || fsync(fd);
    if (close(fd) || failed || rename(tmp, path)) {
        unlink(tmp);
        return 1;
    }
    return scp_ack(io, 1);
}
#endif
