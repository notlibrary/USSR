/* Moscow SSH command console. Authentication grants the configured
 * operator access to the hosted USSR runtime under the daemon's identity. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <cpuid.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <libssh/libssh.h>
#include <libssh/server.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "ssh_console.h"

#define CONFIG "/etc/sshd.conf"
#define KEY "/etc/ssh_host_ed25519_key"
#define ROUNDS 310000

extern char **environ;

struct config {
    char user[65];
    unsigned char salt[16], digest[32];
    unsigned port;
};

/* Moscow's getrandom uses timing alone. Seed OpenSSL from the CPU as
 * Kaliningrad does before generating any SSH session keys. */
static int seed_random(void)
{
    unsigned eax, ebx, ecx, edx;
    unsigned long seed[8];
    if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx) || !(ecx & bit_RDRND))
        return -1;
    for (size_t i = 0; i < sizeof seed / sizeof seed[0]; ++i) {
        unsigned char ready = 0;
        for (int attempt = 0; attempt < 10 && !ready; ++attempt)
            __asm__ volatile("rdrand %0; setc %1" : "=r"(seed[i]), "=qm"(ready));
        if (!ready) {
            OPENSSL_cleanse(seed, sizeof seed);
            return -1;
        }
    }
    RAND_seed(seed, sizeof seed);
    OPENSSL_cleanse(seed, sizeof seed);
    return RAND_status() == 1 ? 0 : -1;
}

static int unhex(unsigned char *out, const char *raw, size_t size)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        const char *a = strchr(digits, raw[2*i]);
        const char *b = strchr(digits, raw[2*i+1]);
        if (!a || !b || !*a || !*b) return -1;
        out[i] = (unsigned char)((a-digits)*16 + (b-digits));
    }
    return 0;
}

static int config_load(struct config *cfg)
{
    FILE *file = fopen(CONFIG, "r");
    if (!file) return -1;
    char salt[33], digest[65], trailing;
    int fields = fscanf(file, "%64s %5u %32s %64s %c",
                        cfg->user, &cfg->port, salt, digest, &trailing);
    fclose(file);
    return fields == 4 && cfg->port > 0 && cfg->port < 65536 &&
           strlen(salt) == 32 && strlen(digest) == 64 &&
           unhex(cfg->salt, salt, sizeof cfg->salt) == 0 &&
           unhex(cfg->digest, digest, sizeof cfg->digest) == 0 ? 0 : -1;
}

static int password_ok(const struct config *cfg, ssh_message msg)
{
    const char *user = ssh_message_auth_user(msg);
    const char *password = ssh_message_auth_password(msg);
    if (!user || !password || strlen(password) > 1024) return 0;
    unsigned char got[32];
    int ok = PKCS5_PBKDF2_HMAC(password, (int)strlen(password), cfg->salt,
                               (int)sizeof cfg->salt, ROUNDS, EVP_sha256(),
                               (int)sizeof got, got) == 1 &&
             CRYPTO_memcmp(got, cfg->digest, sizeof got) == 0 &&
             strcmp(user, cfg->user) == 0;
    OPENSSL_cleanse(got, sizeof got);
    return ok;
}

static int send_bytes(ssh_channel channel, const char *data, size_t size)
{
    while (size) {
        int written = ssh_channel_write(channel, data, (uint32_t)size);
        if (written <= 0) return -1;
        data += written;
        size -= (size_t)written;
    }
    return 0;
}

static void send_text(ssh_channel channel, const char *text)
{
    send_bytes(channel, text, strlen(text));
}

/* Moscow pipes are in-memory buffers, and an empty read gives EAGAIN.
 * For a host-side build, a temporary stream also lets large output finish
 * before we send it, without blocking on a bounded POSIX pipe. */
static int execute(ssh_channel channel, const char *source)
{
    int input = -1, output = -1;
#ifndef USSR_MOSCOW
    FILE *capture = tmpfile();
    if (capture) input = output = fileno(capture);
#else
    int descriptors[2];
    if (pipe(descriptors) == 0) {
        input = descriptors[0];
        output = descriptors[1];
    }
#endif
    int saved_stdout = dup(STDOUT_FILENO);
    int saved_stderr = dup(STDERR_FILENO);
    int status = 1;
    if (output < 0 || saved_stdout < 0 || saved_stderr < 0) {
        send_text(channel, "sshd: cannot prepare command output\r\n");
        goto done;
    }

    fflush(stdout);
    fflush(stderr);
    int redirected = dup2(output, STDOUT_FILENO) >= 0 &&
                     dup2(output, STDERR_FILENO) >= 0;
    if (redirected) {
        status = source ? ussr_ssh_console_eval(source) : ussr_ssh_console_start();
        fflush(stdout);
        fflush(stderr);
    }
    if (dup2(saved_stdout, STDOUT_FILENO) < 0 ||
        dup2(saved_stderr, STDERR_FILENO) < 0)
        _exit(1);
    if (!redirected) {
        send_text(channel, "sshd: cannot redirect command output\r\n");
        goto done;
    }

#ifndef USSR_MOSCOW
    if (lseek(input, 0, SEEK_SET) < 0) {
        status = 1;
        goto done;
    }
#else
    close(output);
    output = -1;
#endif
    char buf[2048], terminal[2 * sizeof buf], previous = '\0';
    for (;;) {
        ssize_t n = read(input, buf, sizeof buf);
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
#ifdef USSR_MOSCOW
            if (errno == EAGAIN) break;
#endif
            status = 1;
            break;
        }
        size_t size = 0;
        for (ssize_t i = 0; i < n; ++i) {
            if (buf[i] == '\n' && previous != '\r') terminal[size++] = '\r';
            terminal[size++] = buf[i];
            previous = buf[i];
        }
        if (send_bytes(channel, terminal, size) < 0) {
            status = 1;
            break;
        }
    }

done:
    if (saved_stdout >= 0) close(saved_stdout);
    if (saved_stderr >= 0) close(saved_stderr);
#ifndef USSR_MOSCOW
    if (capture) fclose(capture);
#else
    if (input >= 0) close(input);
    if (output >= 0) close(output);
#endif
    return status;
}

static int console(ssh_channel channel)
{
    char line[4096], input[256];
    size_t used = 0;
    int overflow = 0, after_cr = 0, status = 0;
    send_text(channel, "Moscow USSR command console\r\nussr> ");
    for (;;) {
        int n = ssh_channel_read_timeout(channel, input, sizeof input, 0, -1);
        if (n == SSH_AGAIN) continue;
        if (n <= 0) return status;
        for (int i = 0; i < n; ++i) {
            unsigned char ch = (unsigned char)input[i];
            int skip_lf = after_cr && ch == '\n';
            after_cr = ch == '\r';
            if (skip_lf) continue;
            if (ch == 4 && used == 0) return status;
            if (ch == '\r' || ch == '\n') {
                line[used] = '\0';
                send_text(channel, "\r\n");
                if (!overflow && strcmp(line, "exit") == 0) return status;
                if (overflow) {
                    send_text(channel, "sshd: command too long\r\n");
                    status = 2;
                } else if (used) {
                    status = execute(channel, line);
                }
                used = 0;
                overflow = 0;
                send_text(channel, "ussr> ");
            } else if (ch == 8 || ch == 127) {
                if (used) {
                    do { --used; } while (used && ((unsigned char)line[used] & 0xc0) == 0x80);
                    send_text(channel, "\b \b");
                }
            } else if (ch == 3) {
                used = 0;
                overflow = 0;
                send_text(channel, "^C\r\nussr> ");
            } else if (ch >= 32) {
                if (used < sizeof line - 1) {
                    line[used++] = (char)ch;
                    if (send_bytes(channel, &input[i], 1) < 0) return 1;
                } else overflow = 1;
            }
        }
    }
}

static void close_channel(ssh_channel channel, int status)
{
    ssh_channel_request_send_exit_status(channel, status);
    ssh_channel_send_eof(channel);
    ssh_channel_close(channel);
    ssh_channel_free(channel);
}

static void serve(ssh_session session, const struct config *cfg)
{
    if (ssh_handle_key_exchange(session) != SSH_OK) return;
    ssh_set_auth_methods(session, SSH_AUTH_METHOD_PASSWORD);
    int authenticated = 0;
    for (int tries = 0; tries < 6 && !authenticated; ++tries) {
        ssh_message msg = ssh_message_get(session);
        if (!msg) return;
        authenticated = ssh_message_type(msg) == SSH_REQUEST_AUTH &&
                        ssh_message_subtype(msg) == SSH_AUTH_METHOD_PASSWORD &&
                        password_ok(cfg, msg);
        if (authenticated) ssh_message_auth_reply_success(msg, 0);
        else {
            if (ssh_message_type(msg) == SSH_REQUEST_AUTH)
                ssh_message_auth_set_methods(msg, SSH_AUTH_METHOD_PASSWORD);
            ssh_message_reply_default(msg);
        }
        ssh_message_free(msg);
    }
    if (!authenticated) return;

    /* Keep the pre-authentication timeout, then allow idle shell clients
     * and time between successive channels on an authenticated connection. */
    long timeout = 0;
    ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &timeout);

    int started = 0;
    ssh_channel channel = NULL;
    for (;;) {
        ssh_message msg = ssh_message_get(session);
        if (!msg) break;
        int type = ssh_message_type(msg), subtype = ssh_message_subtype(msg);
        if (!channel && type == SSH_REQUEST_CHANNEL_OPEN && subtype == SSH_CHANNEL_SESSION) {
            channel = ssh_message_channel_request_open_reply_accept(msg);
            if (!channel) ssh_message_reply_default(msg);
        } else if (channel && type == SSH_REQUEST_CHANNEL &&
                   ssh_message_channel_request_channel(msg) == channel &&
                   subtype == SSH_CHANNEL_REQUEST_PTY) {
            ssh_message_channel_request_reply_success(msg);
        } else if (channel && type == SSH_REQUEST_CHANNEL &&
                   ssh_message_channel_request_channel(msg) == channel &&
                   subtype == SSH_CHANNEL_REQUEST_SHELL) {
            ssh_message_channel_request_reply_success(msg);
            ssh_message_free(msg);
            int status = started ? 0 : execute(channel, NULL);
            if (status == 0) {
                started = 1;
                status = console(channel);
            }
            close_channel(channel, status);
            channel = NULL;
            if (!started) break;
            continue;
        } else if (channel && type == SSH_REQUEST_CHANNEL &&
                   ssh_message_channel_request_channel(msg) == channel &&
                   subtype == SSH_CHANNEL_REQUEST_EXEC) {
            const char *request = ssh_message_channel_request_command(msg);
            char command[4096];
            size_t length = request ? strnlen(request, sizeof command) : sizeof command;
            if (length == sizeof command || length == 0) {
                ssh_message_reply_default(msg);
                ssh_message_free(msg);
                close_channel(channel, 2);
                channel = NULL;
                continue;
            }
            memcpy(command, request, length);
            command[length] = '\0';
            ssh_message_channel_request_reply_success(msg);
            ssh_message_free(msg);
            int status = started ? 0 : execute(channel, NULL);
            if (status == 0) {
                started = 1;
                status = execute(channel, command);
            }
            close_channel(channel, status);
            channel = NULL;
            if (!started) break;
            continue;
        } else {
            ssh_message_reply_default(msg);
        }
        ssh_message_free(msg);
    }
    if (channel) close_channel(channel, 1);
    if (started) ussr_ssh_console_stop();
}

static int start_connection(const char *program, int server, int client)
{
    char descriptor[24];
    snprintf(descriptor, sizeof descriptor, "%d", client);
    char *const args[] = {(char *)program, "--connection", descriptor, NULL};
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error) return error;
    error = posix_spawn_file_actions_addclose(&actions, server);
    if (!error)
        error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    pid_t child;
    if (!error)
        error = posix_spawn(&child, program, &actions, NULL, args, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) return error;
    while (waitpid(child, NULL, 0) < 0) {
        if (errno != EINTR) return errno;
    }
    return 0;
}

int main(int argc, char **argv)
{
    int connection = -1;
    if (argc != 1) {
        char *end;
        if (argc != 3 || strcmp(argv[1], "--connection") != 0) return 2;
        long descriptor = strtol(argv[2], &end, 10);
        if (*end || descriptor < 3 || descriptor > INT_MAX) return 2;
        connection = (int)descriptor;
    }
    struct config cfg;
    if (config_load(&cfg) < 0) {
        fputs("sshd: configure /etc/sshd.conf before starting\n", stderr);
        return 1;
    }
    if (seed_random() < 0) {
        fputs("sshd: Moscow SSH requires a working CPU RDRAND source\n", stderr);
        return 1;
    }
    if (ssh_init() != SSH_OK) return 1;
    ssh_bind listener = ssh_bind_new();
    ssh_key key = NULL;
    if (!listener || ssh_pki_import_privkey_file(KEY, NULL, NULL, NULL, &key) != SSH_OK ||
        ssh_key_type(key) != SSH_KEYTYPE_ED25519 ||
        ssh_bind_options_set(listener, SSH_BIND_OPTIONS_IMPORT_KEY, key) != SSH_OK) {
        fputs("sshd: cannot load the Ed25519 host key\n", stderr);
        return 1;
    }

    if (connection >= 0) {
        /* The nested program owns both libssh and the interpreter. On
         * Moscow exec runs synchronously, so no worker needs to run in
         * parallel with the SSH transport or hold a native VM open. */
        ssh_session session = ssh_new();
        int status = 1;
        if (session) {
            long timeout = 15;
            ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &timeout);
            if (ssh_bind_accept_fd(listener, session, connection) == SSH_OK) {
                serve(session, &cfg);
                ssh_disconnect(session);
                status = 0;
            }
            ssh_free(session);
        }
        ssh_bind_free(listener);
        ssh_finalize();
        return status;
    }

    ssh_bind_free(listener);
    ssh_finalize();
    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(cfg.port)};
    if (server < 0 || bind(server, (struct sockaddr *)&addr, sizeof addr) < 0 ||
        listen(server, 8) < 0) {
        perror("sshd: listener");
        return 1;
    }
    for (;;) {
        int client = accept(server, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) continue;
            perror("sshd: accept");
            break;
        }
        int error = start_connection(argv[0], server, client);
        close(client);
        if (error) fprintf(stderr, "sshd: could not run connection: %s\n", strerror(error));
    }
    close(server);
    return 1;
}
