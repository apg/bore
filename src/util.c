/*
 * util.c - Utility functions for bore
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdarg.h>

/* ============================================================================
 * Hash Functions
 * ============================================================================ */

/* DJB2 hash */
uint32_t bore_hash_string(const char *str)
{
    uint32_t hash = 5381;
    int c;

    while ((c = (unsigned char)*str++) != 0)
        hash = ((hash << 5) + hash) + (uint32_t)c;

    return hash;
}

/* Simple file content hash */
uint32_t bore_hash_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    uint32_t hash = 5381;
    int c;

    while ((c = fgetc(f)) != EOF)
        hash = ((hash << 5) + hash) + (uint32_t)c;

    fclose(f);
    return hash;
}

/* ============================================================================
 * String Utilities
 * ============================================================================ */

char *bore_strdup(const char *s)
{
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *dup = bore_malloc(len);
    memcpy(dup, s, len);
    return dup;
}

char *bore_strndup(const char *s, size_t n)
{
    if (!s) return NULL;
    size_t len = strlen(s);
    if (len > n) len = n;
    char *dup = bore_malloc(len + 1);
    memcpy(dup, s, len);
    dup[len] = '\0';
    return dup;
}

void bore_str_tolower(char *s)
{
    if (!s) return;
    for (; *s; s++)
        *s = (char)tolower((unsigned char)*s);
}

bool bore_str_eq_nocase(const char *a, const char *b)
{
    if (!a || !b) return a == b;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == *b;
}

/* ============================================================================
 * File Utilities
 * ============================================================================ */

char *bore_read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size < 0) {
        fclose(f);
        return NULL;
    }

    char *buf = bore_malloc((size_t)size + 1);
    size_t nread = fread(buf, 1, (size_t)size, f);
    buf[nread] = '\0';
    fclose(f);

    if (len) *len = nread;
    return buf;
}

char *bore_read_line(FILE *f, char *buf, size_t bufsize)
{
    if (bufsize > INT_MAX) bufsize = INT_MAX;
    if (!fgets(buf, (int)bufsize, f))
        return NULL;

    /* Remove trailing newline */
    size_t len = strlen(buf);
    if (len > 0 && buf[len-1] == '\n') {
        buf[len-1] = '\0';
        len--;
    }
    if (len > 0 && buf[len-1] == '\r') {
        buf[len-1] = '\0';
    }

    return buf;
}

bool bore_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

uint64_t bore_file_mtime(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
    return (uint64_t)st.st_mtime;
}

uint64_t bore_file_size(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
    return (uint64_t)st.st_size;
}

bool bore_is_directory(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return false;
    return S_ISDIR(st.st_mode);
}

/* Check if file appears to be text (not binary) */
bool bore_is_text_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    /* Read first 512 bytes and check for null bytes */
    unsigned char buf[512];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);

    for (size_t i = 0; i < n; i++) {
        if (buf[i] == 0)
            return false;
    }
    return true;
}

char *bore_join_path(const char *dir, const char *file)
{
    if (!dir || !*dir)
        return bore_strdup(file);
    if (!file || !*file)
        return bore_strdup(dir);

    size_t dlen = strlen(dir);
    size_t flen = strlen(file);
    bool need_sep = (dir[dlen-1] != '/');

    char *path = bore_malloc(dlen + flen + 2);
    memcpy(path, dir, dlen);
    if (need_sep) {
        path[dlen] = '/';
        dlen++;
    }
    memcpy(path + dlen, file, flen + 1);

    return path;
}

/*
 * Find repository root by looking for VCS directories.
 * Walks up from start_path looking for .git, .hg, .svn, etc.
 * Returns allocated string with repo root, or NULL if not found.
 */
char *bore_find_repo_root(const char *start_path)
{
    static const char *vcs_dirs[] = {
        ".git", ".hg", ".svn", ".bzr", "_darcs", ".fossil", NULL
    };

    char path[BORE_MAX_PATH];
    strncpy(path, start_path, BORE_MAX_PATH - 1);
    path[BORE_MAX_PATH - 1] = '\0';

    /* If start_path is a file, get its directory */
    if (!bore_is_directory(path)) {
        char *last_slash = strrchr(path, '/');
        if (last_slash) {
            *last_slash = '\0';
        } else {
            /* No directory component, use current dir */
            strcpy(path, ".");
        }
    }

    /* Walk up the directory tree */
    while (path[0]) {
        for (const char **vcs = vcs_dirs; *vcs; vcs++) {
            char *check = bore_join_path(path, *vcs);
            bool found = bore_is_directory(check);
            free(check);
            if (found) {
                return bore_strdup(path);
            }
        }

        /* Move to parent directory */
        char *last_slash = strrchr(path, '/');
        if (!last_slash || last_slash == path) {
            /* Reached root or no more slashes */
            break;
        }
        *last_slash = '\0';
    }

    return NULL;
}

/* ============================================================================
 * Memory
 * ============================================================================ */

void *bore_malloc(size_t size)
{
    void *p = malloc(size);
    if (!p && size > 0) {
        bore_error("out of memory");
        exit(BORE_EXIT_ERROR);
    }
    return p;
}

void *bore_calloc(size_t nmemb, size_t size)
{
    void *p = calloc(nmemb, size);
    if (!p && nmemb > 0 && size > 0) {
        bore_error("out of memory");
        exit(BORE_EXIT_ERROR);
    }
    return p;
}

void *bore_realloc(void *ptr, size_t size)
{
    void *p = realloc(ptr, size);
    if (!p && size > 0) {
        bore_error("out of memory");
        exit(BORE_EXIT_ERROR);
    }
    return p;
}

/* ============================================================================
 * Error Handling
 * ============================================================================ */

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#endif

void bore_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "bore: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

void bore_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "bore: warning: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

#ifdef __clang__
#pragma clang diagnostic pop
#endif
