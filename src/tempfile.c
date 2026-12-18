#define _XOPEN_SOURCE 700

#include "../include/k88_api.h"
#include <stdlib.h>
#include <unistd.h>

FILE *open_temp_file(char *path, size_t path_size) {
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = "/tmp";
    int n = snprintf(path, path_size, "%s/k88_XXXXXX", dir);
    if (n < 0 || (size_t)n >= path_size) return NULL;

    // mkstemp picks an unpredictable name and creates the file with mode 0600
    int fd = mkstemp(path);
    if (fd < 0) { perror("mkstemp"); return NULL; }
    FILE *f = fdopen(fd, "w+b");
    if (!f) { perror("fdopen"); close(fd); unlink(path); }
    return f;
}
