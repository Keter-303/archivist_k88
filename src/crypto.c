#include "../include/k88_api.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

// Encrypted file: magic | salt | nonce | ciphertext | tag
#define MAGIC "K88ENC1\n"
#define MAGIC_SIZE 8
#define SALT_SIZE 16
#define NONCE_SIZE 12
#define TAG_SIZE 16
#define HEADER_SIZE (MAGIC_SIZE + SALT_SIZE + NONCE_SIZE)
#define KEY_SIZE 32
#define ITERATIONS 600000  // makes every guess of the password slow

static int derive_key(const char *password, const uint8_t *salt, uint8_t *key) {
    return PKCS5_PBKDF2_HMAC(password, (int)strlen(password), salt, SALT_SIZE, ITERATIONS,
                             EVP_sha256(), KEY_SIZE, key) == 1 ? 0 : -1;
}

int encrypt_data(const uint8_t *data, size_t len, const char *password, uint8_t **out_data, size_t *out_len) {
    *out_data = NULL;
    *out_len = 0;
    if (len > INT_MAX) { fprintf(stderr, "Too large to encrypt.\n"); return -1; }

    int result = -1, n = 0, final_n = 0;
    uint8_t key[KEY_SIZE];
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    uint8_t *out = malloc(HEADER_SIZE + len + TAG_SIZE);
    if (!ctx || !out) goto cleanup;

    uint8_t *salt = out + MAGIC_SIZE, *nonce = salt + SALT_SIZE, *body = out + HEADER_SIZE;
    memcpy(out, MAGIC, MAGIC_SIZE);
    // A new salt and nonce every time: the same file and password never give the same output
    if (RAND_bytes(salt, SALT_SIZE + NONCE_SIZE) != 1) goto cleanup;
    if (derive_key(password, salt, key) != 0) goto cleanup;

    // GCM encrypts and also signs the data; the header is signed but not encrypted
    if (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, key, nonce) != 1) goto cleanup;
    if (EVP_EncryptUpdate(ctx, NULL, &n, out, HEADER_SIZE) != 1) goto cleanup;
    if (EVP_EncryptUpdate(ctx, body, &n, data, (int)len) != 1) goto cleanup;
    if (EVP_EncryptFinal_ex(ctx, body + n, &final_n) != 1) goto cleanup;
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, TAG_SIZE, body + len) != 1) goto cleanup;

    *out_data = out;
    *out_len = HEADER_SIZE + len + TAG_SIZE;
    result = 0;

cleanup:
    OPENSSL_cleanse(key, sizeof(key));
    EVP_CIPHER_CTX_free(ctx);
    if (result != 0) { fprintf(stderr, "Encryption failed.\n"); free(out); }
    return result;
}

int decrypt_data(const uint8_t *data, size_t len, const char *password, uint8_t **out_data, size_t *out_len) {
    *out_data = NULL;
    *out_len = 0;
    if (len < HEADER_SIZE + TAG_SIZE || memcmp(data, MAGIC, MAGIC_SIZE) != 0) {
        fprintf(stderr, "Not an encrypted K88 archive.\n");
        return -1;
    }
    size_t body_len = len - HEADER_SIZE - TAG_SIZE;
    if (body_len > INT_MAX) return -1;

    int result = -1, n = 0, final_n = 0;
    uint8_t key[KEY_SIZE], tag[TAG_SIZE];
    const uint8_t *salt = data + MAGIC_SIZE, *nonce = salt + SALT_SIZE, *body = data + HEADER_SIZE;
    memcpy(tag, body + body_len, TAG_SIZE);
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    uint8_t *out = malloc(body_len + 1);  // +1: malloc(0) may return NULL
    if (!ctx || !out) goto cleanup;
    if (derive_key(password, salt, key) != 0) goto cleanup;

    if (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, key, nonce) != 1) goto cleanup;
    if (EVP_DecryptUpdate(ctx, NULL, &n, data, HEADER_SIZE) != 1) goto cleanup;
    if (EVP_DecryptUpdate(ctx, out, &n, body, (int)body_len) != 1) goto cleanup;
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, TAG_SIZE, tag) != 1) goto cleanup;
    // Checks the signature. Until it passes, the decrypted bytes must not be used.
    if (EVP_DecryptFinal_ex(ctx, out + n, &final_n) != 1) {
        fprintf(stderr, "Wrong password or damaged archive.\n");
        goto cleanup;
    }
    *out_data = out;
    *out_len = body_len;
    result = 0;

cleanup:
    OPENSSL_cleanse(key, sizeof(key));
    EVP_CIPHER_CTX_free(ctx);
    if (result != 0) free(out);
    return result;
}

static uint8_t *read_file_to_buffer(const char *path, size_t *len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) { perror("Error opening file for reading"); return NULL; }
    uint8_t *buffer = NULL;
    long size = -1;
    if (fseek(fp, 0, SEEK_END) == 0) size = ftell(fp);
    rewind(fp);
    if (size >= 0) buffer = malloc((size_t)size + 1);
    if (buffer && fread(buffer, 1, (size_t)size, fp) != (size_t)size) { free(buffer); buffer = NULL; }
    if (!buffer) fprintf(stderr, "Error reading '%s'.\n", path);
    else *len = (size_t)size;
    fclose(fp);
    return buffer;
}

static int write_buffer_to_file(const char *path, const uint8_t *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    if (!fp) { perror("Error opening file for writing"); return -1; }
    int written = fwrite(data, 1, len, fp) == len;
    if (fclose(fp) != 0 || !written) { perror("Error writing file"); return -1; }
    return 0;
}

typedef int (*crypt_fn)(const uint8_t *, size_t, const char *, uint8_t **, size_t *);

static int crypt_file(crypt_fn crypt, const char *in_path, const char *out_path, const char *password) {
    size_t in_len = 0, out_len = 0;
    uint8_t *out = NULL, *in = read_file_to_buffer(in_path, &in_len);
    if (!in) return -1;
    int result = crypt(in, in_len, password, &out, &out_len);
    if (result == 0) result = write_buffer_to_file(out_path, out, out_len);
    free(in);
    free(out);
    return result;
}

int encrypt_file_openssl(const char *in_path, const char *out_path, const char *password) {
    return crypt_file(encrypt_data, in_path, out_path, password);
}

int decrypt_file_openssl(const char *in_path, const char *out_path, const char *password) {
    return crypt_file(decrypt_data, in_path, out_path, password);
}
