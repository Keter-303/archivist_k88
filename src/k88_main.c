#define _XOPEN_SOURCE 700

#include "../include/k88_api.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <openssl/crypto.h>

#define MAX_PATH_LEN 4096
#define MAX_PASSWORD 1024

static void print_help(const char *program_name) {
    printf("Usage: %s OPTION INPUT [-s]\n\n", program_name);
    printf("  -c, --compress   Compress a file or a directory into INPUT.k88\n");
    printf("  -e, --extract    Extract INPUT, which must end with .k88\n");
    printf("  -s, --secure     Encrypt or decrypt; asks for the password\n");
    printf("  -h, --help       Show this help\n\n");
    printf("Examples:\n");
    printf("  %s -c my_files -s\n", program_name);
    printf("  %s -e my_files.k88 -s\n", program_name);
}

// Reads a line without showing it. The password is not an argument on purpose: arguments stay
// in the shell history and other users see them in the list of processes.
static bool read_password(const char *prompt, char *password) {
    struct termios old, hidden;
    bool terminal = tcgetattr(STDIN_FILENO, &old) == 0;
    if (terminal) {
        fputs(prompt, stderr);
        hidden = old;
        hidden.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &hidden);
    }
    bool ok = fgets(password, MAX_PASSWORD, stdin) != NULL;
    if (terminal) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &old);
        fputc('\n', stderr);
    }
    if (ok) password[strcspn(password, "\r\n")] = '\0';
    if (!ok || !*password) { fprintf(stderr, "Error: no password given.\n"); return false; }
    return true;
}

static bool read_new_password(char *password) {
    if (!read_password("Password: ", password)) return false;
    if (!isatty(STDIN_FILENO)) return true;
    char again[MAX_PASSWORD];
    bool same = read_password("Repeat the password: ", again) && strcmp(password, again) == 0;
    OPENSSL_cleanse(again, sizeof(again));
    if (!same) fprintf(stderr, "Error: the passwords do not match.\n");
    return same;
}

static char *generate_path_name(const char *input_path, bool is_compress) {
    char *new_path = (char *)malloc(MAX_PATH_LEN);
    if (new_path == NULL) {
        perror("Memory allocation error");
        return NULL;
    }

    if (is_compress) {
        // "photos/" must become "photos.k88", not a hidden file inside the directory
        size_t len = strlen(input_path);
        while (len > 1 && input_path[len - 1] == '/') len--;
        snprintf(new_path, MAX_PATH_LEN, "%.*s.k88", (int)len, input_path);
    } else {
        size_t len = strlen(input_path);
        const char *ext = ".k88";
        size_t ext_len = strlen(ext);

        if (len >= ext_len && strcmp(input_path + len - ext_len, ext) == 0) {
            snprintf(new_path, len - ext_len + 1, "%s", input_path);
        } else {
            snprintf(new_path, MAX_PATH_LEN, "%s_extracted", input_path);
        }
    }
    return new_path;
}

static char *get_unique_output_path(const char *base_path) {
    char *final_path = (char *)malloc(MAX_PATH_LEN);
    if (!final_path) {
        perror("malloc error");
        return NULL;
    }

    strncpy(final_path, base_path, MAX_PATH_LEN);
    final_path[MAX_PATH_LEN - 1] = '\0';

    if (access(final_path, F_OK) != 0) {
        return final_path;
    }

    fprintf(stderr, "Warning: object '%s' already exists. Searching for a unique name...\n", base_path);

    int counter = 1;
    char temp_path[MAX_PATH_LEN];
    size_t base_len = strlen(base_path);

    while (counter < 1000) {
        if (base_len + 10 >= MAX_PATH_LEN) {
            fprintf(stderr, "Error: path too long to add suffix.\n");
            free(final_path);
            return NULL;
        }

        snprintf(temp_path, MAX_PATH_LEN, "%s(%d)", base_path, counter);

        if (access(temp_path, F_OK) != 0) {
            strncpy(final_path, temp_path, MAX_PATH_LEN);
            final_path[MAX_PATH_LEN - 1] = '\0';
            return final_path;
        }

        counter++;
    }

    fprintf(stderr, "Error: could not find a unique filename for extraction.\n");
    free(final_path);
    return NULL;
}

static int do_compress(const char *input, const char *password) {
    char *archive_path = generate_path_name(input, true);
    if (!archive_path) return -1;

    int result;
    if (password) {
        // The unencrypted archive exists only as a private temporary file
        char plain[MY_PATH_MAX];
        FILE *tmp = open_temp_file(plain, sizeof(plain));
        result = tmp ? 0 : -1;
        if (tmp) {
            fclose(tmp);
            result = compress_file(input, plain);
            if (result == 0) result = encrypt_file_openssl(plain, archive_path, password);
            unlink(plain);
        }
    } else {
        result = compress_file(input, archive_path);
    }
    if (result == 0) printf("Saved: %s%s\n", archive_path, password ? " (encrypted)" : "");
    free(archive_path);
    return result;
}

static int do_extract(const char *input, const char *password) {
    size_t len = strlen(input);
    if (len <= 4 || strcmp(input + len - 4, ".k88") != 0) {
        fprintf(stderr, "Error: '%s' must have the extension .k88.\n", input);
        return -1;
    }
    char plain[MY_PATH_MAX];
    const char *archive = input;
    if (password) {
        FILE *tmp = open_temp_file(plain, sizeof(plain));
        if (!tmp) return -1;
        fclose(tmp);
        archive = plain;
    }
    int result = password ? decrypt_file_openssl(input, plain, password) : 0;
    if (result == 0) {
        char *base = generate_path_name(input, false);
        char *output = base ? get_unique_output_path(base) : NULL;
        result = output ? extract_file(archive, output) : -1;
        if (result == 0) printf("Extracted to: %s\n", output);
        free(base);
        free(output);
    }
    if (password) unlink(plain);
    return result;
}

int main(int argc, char *argv[]) {
    if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        print_help(argv[0]);
        return 0;
    }
    bool compress = argc >= 2 && (strcmp(argv[1], "-c") == 0 || strcmp(argv[1], "--compress") == 0);
    bool extract = argc >= 2 && (strcmp(argv[1], "-e") == 0 || strcmp(argv[1], "--extract") == 0);
    bool secure = argc == 4 && (strcmp(argv[3], "-s") == 0 || strcmp(argv[3], "--secure") == 0);
    if ((!compress && !extract) || (argc != 3 && !secure)) {
        print_help(argv[0]);
        return 1;
    }

    char password[MAX_PASSWORD] = "";
    if (secure && !(compress ? read_new_password(password) : read_password("Password: ", password))) return 1;

    const char *key = secure ? password : NULL;
    int result = compress ? do_compress(argv[2], key) : do_extract(argv[2], key);
    OPENSSL_cleanse(password, sizeof(password));
    if (result != 0) fprintf(stderr, "Error: could not %s '%s'.\n", compress ? "compress" : "extract", argv[2]);
    return result == 0 ? 0 : 1;
}
