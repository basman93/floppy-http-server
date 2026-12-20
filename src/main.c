#include "http.h"
#include "tmr.h"
#include "ini.h"
#include "sha256.h"
#include "module.h"
#include "floppy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#endif

static void usage(const char *argv0)
{
    fprintf(stderr,
            "Usage: %s [--wsl] [--cross-site] [--hosts LIST] [--port N] [--data DIR] [--db DIR] [--config FILE]\n"
            "       %s --sha256 TEXT\n"
            "  Bind %s:%d and serve static files from '%s'.\n"
            "  Databases are stored under '%s'.\n"
            "  Settings: defaults < %s < CLI parameters.\n"
            "  --wsl         bind 0.0.0.0 (WSL / port forward)\n"
            "  --hosts LIST  extra Host names, comma-separated, or *\n"
            "  --cross-site  allow foreign Origin/Referer and send CORS headers\n"
            "  --port N      TCP port (1-65535)\n"
            "  --data D      directory of static files\n"
            "  --db D        directory of database copies\n"
            "  --config F    config file (default %s, optional)\n"
            "  --sha256 TEXT print SHA-256 hex of TEXT and exit\n",
            argv0,
            argv0,
            "127.0.0.1",
            FLOPPY_PORT,
            FLOPPY_DATA_DIR,
            FLOPPY_DB_DIR,
            FLOPPY_CONFIG,
            FLOPPY_CONFIG);
}

static int is_dir(const char *path)
{
#ifdef _WIN32
    struct _stat st;
    return _stat(path, &st) == 0 && (st.st_mode & _S_IFDIR) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static int parse_port(const char *s, int *out)
{
    char *end;
    long v;

    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < 1 || v > 65535) {
        return -1;
    }
    *out = (int)v;
    return 0;
}

static int set_path(char *dst, size_t dstsz, const char *src)
{
    size_t n;

    if (src == NULL) {
        return -1;
    }
    n = strlen(src);
    if (n == 0 || n >= dstsz) {
        return -1;
    }
    memcpy(dst, src, n + 1);
    return 0;
}

int main(int argc, char **argv)
{
    int wsl = 0;
    int port = FLOPPY_PORT;
    char data_dir[FLOPPY_PATH_MAX];
    char db_dir[FLOPPY_PATH_MAX];
    const char *config_path = FLOPPY_CONFIG;
    int config_required = 0;
    int i;
    int listen_fd;
    struct sockaddr_in addr;
    int yes = 1;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sha256") == 0) {
            char hex[65];
            if (argc != 3 || i != 1 || argv[2] == NULL) {
                usage(argv[0]);
                return 1;
            }
            sha256_hex((const unsigned char *)argv[2], strlen(argv[2]), hex);
            puts(hex);
            return 0;
        }
    }

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
    umask(077);
#endif

    memcpy(data_dir, FLOPPY_DATA_DIR, sizeof FLOPPY_DATA_DIR);
    memcpy(db_dir, FLOPPY_DB_DIR, sizeof FLOPPY_DB_DIR);

    /* First pass: help, and which config file to read. */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--config") == 0) {
            if (i + 1 >= argc) {
                usage(argv[0]);
                return 1;
            }
            config_path = argv[++i];
            config_required = 1;
        }
    }

    if (ini_load(config_path, config_required, &port, data_dir, sizeof data_dir,
                 db_dir, sizeof db_dir, &wsl) != 0) {
        return 1;
    }

    /* CLI overrides config and defaults. */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--wsl") == 0) {
            wsl = 1;
        } else if (strcmp(argv[i], "--cross-site") == 0) {
            http_set_cross_site(1);
        } else if (strcmp(argv[i], "--hosts") == 0) {
            if (i + 1 >= argc || http_set_hosts(argv[++i]) != 0) {
                usage(argv[0]);
                return 1;
            }
        } else if (strcmp(argv[i], "--port") == 0) {
            if (i + 1 >= argc || parse_port(argv[++i], &port) != 0) {
                usage(argv[0]);
                return 1;
            }
        } else if (strcmp(argv[i], "--data") == 0) {
            if (i + 1 >= argc || set_path(data_dir, sizeof data_dir, argv[++i]) != 0) {
                usage(argv[0]);
                return 1;
            }
        } else if (strcmp(argv[i], "--db") == 0) {
            if (i + 1 >= argc || set_path(db_dir, sizeof db_dir, argv[++i]) != 0) {
                usage(argv[0]);
                return 1;
            }
        } else if (strcmp(argv[i], "--config") == 0) {
            if (i + 1 >= argc) {
                usage(argv[0]);
                return 1;
            }
            i++;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--sha256") == 0) {
            usage(argv[0]);
            return 1;
        } else {
            usage(argv[0]);
            return 1;
        }
    }

    http_set_port(port);
    if (http_set_data_dir(data_dir) != 0) {
        fprintf(stderr, "Invalid data directory %s\n", data_dir);
        return 1;
    }
    if (tmr_set_db_dir(db_dir) != 0) {
        fprintf(stderr, "Invalid database directory %s\n", db_dir);
        return 1;
    }
    if (!is_dir(data_dir)) {
        fprintf(stderr, "Data directory not found: %s\n", data_dir);
        return 1;
    }
    if (!is_dir(db_dir)) {
        fprintf(stderr, "Database directory not found: %s\n", db_dir);
        return 1;
    }

    module_set_host(port, data_dir, db_dir);
    if (module_queued() > 0) {
        if (module_load_all() != 0 ||
            ini_apply_modules(config_path) != 0 ||
            module_init_all() != 0) {
            return 1;
        }
    }

#ifdef _WIN32
    listen_fd = (int)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_fd == INVALID_SOCKET) {
        fprintf(stderr, "socket failed\n");
        return 1;
    }
#else
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return 1;
    }
#endif

    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof yes);

    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(wsl ? INADDR_ANY : INADDR_LOOPBACK);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
#ifdef _WIN32
        fprintf(stderr, "bind failed on port %d\n", port);
#else
        perror("bind");
#endif
        return 1;
    }
    if (listen(listen_fd, FLOPPY_LISTEN_BACKLOG) != 0) {
#ifdef _WIN32
        fprintf(stderr, "listen failed\n");
#else
        perror("listen");
#endif
        return 1;
    }

    fprintf(stderr, "floppy-http-server listening on http://%s:%d\n",
            wsl ? "0.0.0.0" : "127.0.0.1", port);
    fprintf(stderr, "static files: %s\n", data_dir);
    fprintf(stderr, "databases:    %s\n", db_dir);
    if (module_queued() > 0) {
        fprintf(stderr, "modules:      %d\n", module_queued());
    }

    for (;;) {
        int client;
#ifdef _WIN32
        client = (int)accept(listen_fd, NULL, NULL);
        if (client == INVALID_SOCKET) {
            continue;
        }
#else
        client = accept(listen_fd, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            continue;
        }
#endif
        if (module_on_accept(client) != 0) {
            floppy_io_close(client);
            continue;
        }
        http_handle(client);
    }

    return 0;
}
