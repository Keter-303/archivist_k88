#define _XOPEN_SOURCE 700

#include "../include/k88_api.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <zlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <limits.h>
#include <errno.h>

#define CHUNK 16384
#define K88_MAGIC "K88ARC\n"

static uint32_t from_be32(uint32_t v) {
    return ((v >> 24) & 0xff) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | ((v << 24) & 0xff000000);
}

static uint64_t from_be64(uint64_t v) {
    uint64_t r = 0;
    for (int i = 0; i < 8; ++i) r = (r << 8) | ((v >> (56 - i*8)) & 0xff);
    return r;
}

static int read_all(FILE *f, void *buf, size_t len) {
    return fread(buf, 1, len, f) == len ? 0 : -1;
}

// Unpacks the zlib stream of input_path into out_fp.
static int inflate_to(const char *input_path, FILE *out_fp) {
    FILE *in_fp = fopen(input_path, "rb");
    if (!in_fp) { perror("fopen input"); return -1; }

    unsigned char in[CHUNK];
    unsigned char out[CHUNK];
    z_stream strm;
    memset(&strm, 0, sizeof(strm));
    if (inflateInit(&strm) != Z_OK) { fprintf(stderr, "inflateInit failed\n"); fclose(in_fp); return -1; }

    int result = Z_OK;
    while (result != Z_STREAM_END) {
        strm.avail_in = fread(in, 1, CHUNK, in_fp);
        if (strm.avail_in == 0) break;  // the end of the file before the end of the stream
        strm.next_in = in;
        do {
            strm.avail_out = CHUNK; strm.next_out = out;
            result = inflate(&strm, Z_NO_FLUSH);
            if (result != Z_OK && result != Z_STREAM_END && result != Z_BUF_ERROR) goto cleanup;
            size_t have = CHUNK - strm.avail_out;
            if (fwrite(out, 1, have, out_fp) != have) { result = Z_ERRNO; goto cleanup; }
        } while (strm.avail_out == 0);
    }

cleanup:
    inflateEnd(&strm);
    fclose(in_fp);
    if (result != Z_STREAM_END) { fprintf(stderr, "Damaged archive\n"); return -1; }
    return 0;
}

// An archive may come from anyone: a name like "../../.bashrc" must not leave the output directory.
static bool is_safe_path(const char *path) {
    if (path[0] == '/') return false;
    while (*path) {
        size_t len = strcspn(path, "/");
        if (len == 2 && path[0] == '.' && path[1] == '.') return false;
        path += len;
        if (*path == '/') path++;
    }
    return true;
}

static int extract_content(FILE *arc, const char *outpath, uint64_t remaining, uint32_t mode) {
    FILE *of = fopen(outpath, "wb");
    if (!of) { perror(outpath); return -1; }
    unsigned char buf[CHUNK];
    while (remaining > 0) {
        size_t n = remaining > CHUNK ? CHUNK : (size_t)remaining;
        if (read_all(arc, buf, n) != 0 || fwrite(buf, 1, n, of) != n) { fclose(of); return -1; }
        remaining -= n;
    }
    if (fclose(of) != 0) return -1;
    return chmod(outpath, mode & 0777);  // no setuid from a stranger's archive
}

// One entry: type | path length | path | size | mode | content. Returns 1 at the end of the archive.
static int extract_entry(FILE *arc, const char *output_dir) {
    unsigned char type;
    if (fread(&type, 1, 1, arc) != 1) return feof(arc) ? 1 : -1;

    uint32_t pathlen, mode;
    uint64_t fsize;
    char path[MY_PATH_MAX], outpath[MY_PATH_MAX];
    if (read_all(arc, &pathlen, sizeof(pathlen)) != 0) return -1;
    pathlen = from_be32(pathlen);
    if (pathlen >= MY_PATH_MAX || read_all(arc, path, pathlen) != 0) return -1;
    path[pathlen] = '\0';
    if (read_all(arc, &fsize, sizeof(fsize)) != 0 || read_all(arc, &mode, sizeof(mode)) != 0) return -1;
    fsize = from_be64(fsize);
    mode = from_be32(mode);

    if (strlen(path) != pathlen || !is_safe_path(path)) {
        fprintf(stderr, "Unsafe path in the archive: %s\n", path);
        return -1;
    }
    if (snprintf(outpath, MY_PATH_MAX, "%s/%s", output_dir, path) >= MY_PATH_MAX) return -1;

    if (type == 'D') {
        // The owner keeps access, or the files inside could not be created
        if (mkdir(outpath, (mode & 0777) | 0700) != 0 && errno != EEXIST) { perror(outpath); return -1; }
        return 0;
    }
    if (type == 'F') return extract_content(arc, outpath, fsize, mode);
    fprintf(stderr, "Unknown entry type\n");
    return -1;
}

int extract_file(const char *input_path, const char *output_dir) {
    char tmpl[MY_PATH_MAX];
    FILE *arc = open_temp_file(tmpl, sizeof(tmpl));
    if (!arc) return -1;

    int result = inflate_to(input_path, arc);
    rewind(arc);

    char magic[sizeof(K88_MAGIC) - 1];
    if (result == 0 && (read_all(arc, magic, sizeof(magic)) != 0 || memcmp(magic, K88_MAGIC, sizeof(magic)) != 0)) {
        fprintf(stderr, "Invalid archive\n");
        result = -1;
    }
    if (result == 0 && mkdir(output_dir, 0755) != 0 && errno != EEXIST) { perror(output_dir); result = -1; }
    while (result == 0) result = extract_entry(arc, output_dir);

    fclose(arc);
    unlink(tmpl);
    return result == 1 ? 0 : -1;
}
