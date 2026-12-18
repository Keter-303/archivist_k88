#ifndef K88_API_H
#define K88_API_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define MY_PATH_MAX 4099

// All functions return 0 on success and -1 on failure.

int compress_file(const char *input_path, const char *output_path);
int extract_file(const char *input_path, const char *output_dir);

// The caller frees *out_data. Decryption fails if the password is wrong or a byte was changed.
int encrypt_data(const uint8_t *data, size_t len, const char *password, uint8_t **out_data, size_t *out_len);
int decrypt_data(const uint8_t *data, size_t len, const char *password, uint8_t **out_data, size_t *out_len);

int encrypt_file_openssl(const char *in_path, const char *out_path, const char *password);
int decrypt_file_openssl(const char *in_path, const char *out_path, const char *password);

// Creates a new file only this user can read; its name goes to path. The caller removes it.
FILE *open_temp_file(char *path, size_t path_size);

#endif
