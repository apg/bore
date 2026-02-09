/*
 * index.c - Index creation and caching for bore
 *
 * Maintains a .bore/index file in the search root that caches
 * tokenized file contents for faster repeated searches.
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <errno.h>

#define INDEX_DIR ".bore"
#define INDEX_FILE "index"

/*
 * Index file format (version 3):
 *
 * Header:
 *   uint32_t magic       (BORE_INDEX_MAGIC)
 *   uint32_t version     (BORE_INDEX_VERSION)
 *   uint32_t file_count
 *   uint32_t df_count    (TF-IDF document frequency entries)
 *   uint32_t total_docs  (total documents indexed)
 *   uint32_t files_seen  (total files encountered)
 *
 * TF-IDF document frequency table:
 *   For each df entry:
 *     uint16_t term_len
 *     char[term_len] term (null-terminated)
 *     uint32_t doc_count
 *
 * File entries:
 *   For each file:
 *     uint16_t path_len
 *     char[path_len] path (relative, null-terminated)
 *     uint64_t mtime
 *     uint64_t size
 *     uint32_t hash
 *     uint32_t token_count
 *     For each token:
 *       uint16_t word_len
 *       char[word_len] word (null-terminated)
 *       uint32_t line
 *       uint32_t col
 */

static char *get_index_path(const char *root)
{
    char *dir = bore_join_path(root, INDEX_DIR);
    char *path = bore_join_path(dir, INDEX_FILE);
    free(dir);
    return path;
}

static bool ensure_index_dir(const char *root)
{
    char *dir = bore_join_path(root, INDEX_DIR);
    if (!bore_is_directory(dir)) {
        if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
            free(dir);
            return false;
        }
    }
    free(dir);
    return true;
}

/*
 * Tokenize file contents into words.
 */
static int tokenize_file(const char *path, bore_token_t **tokens_out)
{
    char *content = bore_read_file(path, NULL);
    if (!content) {
        *tokens_out = NULL;
        return 0;
    }

    bore_token_t *tokens = NULL;
    int token_count = 0;
    int token_cap = 0;

    int line = 1;
    int col = 1;
    char *p = content;

    while (*p) {
        /* Skip whitespace and track position */
        while (*p && !isalnum((unsigned char)*p) && *p != '_') {
            if (*p == '\n') {
                line++;
                col = 1;
            } else {
                col++;
            }
            p++;
        }
        if (!*p) break;

        /* Extract identifier/word */
        const char *start = p;
        int start_col = col;
        while (*p && (isalnum((unsigned char)*p) || *p == '_')) {
            col++;
            p++;
        }

        size_t len = (size_t)(p - start);
        if (len > 0 && len < BORE_MAX_WORD) {
            /* Split the identifier and add each part */
            char *ident = bore_strndup(start, len);
            char *parts[BORE_MAX_TERMS];
            int part_count = bore_split_identifier(ident, parts, BORE_MAX_TERMS);

            for (int i = 0; i < part_count; i++) {
                if (token_count >= token_cap) {
                    token_cap = token_cap ? token_cap * 2 : 256;
                    tokens = bore_realloc(tokens, (size_t)token_cap * sizeof(bore_token_t));
                }

                bore_token_t *tok = &tokens[token_count++];
                strncpy(tok->word, parts[i], BORE_MAX_WORD - 1);
                tok->word[BORE_MAX_WORD - 1] = '\0';
                tok->line = line;
                tok->col = start_col;

                free(parts[i]);
            }
            free(ident);
        }
    }

    free(content);
    *tokens_out = tokens;
    return token_count;
}

/*
 * Initialize or rebuild the hash table for file lookups.
 */
static void rebuild_file_hash(bore_index_t *idx)
{
    if (!idx) return;

    /* Allocate hash table if needed */
    if (!idx->file_hash) {
        idx->file_hash = bore_calloc(BORE_HASH_TABLE_SIZE, sizeof(bore_file_hash_t));
    } else {
        /* Clear existing hash table */
        memset(idx->file_hash, 0, BORE_HASH_TABLE_SIZE * sizeof(bore_file_hash_t));
    }

    /* Insert all files into hash table */
    for (uint32_t i = 0; i < idx->file_count; i++) {
        uint32_t hash = bore_hash_string(idx->files[i].path);
        if (hash == 0) hash = 1;  /* Reserve 0 for empty slots */

        uint32_t slot = hash & (BORE_HASH_TABLE_SIZE - 1);

        /* Linear probing */
        while (idx->file_hash[slot].hash != 0) {
            slot = (slot + 1) & (BORE_HASH_TABLE_SIZE - 1);
        }

        idx->file_hash[slot].hash = hash;
        idx->file_hash[slot].file_idx = i;
    }
}

/*
 * Add a single file to the hash table.
 */
static void hash_table_insert(bore_index_t *idx, uint32_t file_idx)
{
    if (!idx || !idx->file_hash) return;

    uint32_t hash = bore_hash_string(idx->files[file_idx].path);
    if (hash == 0) hash = 1;

    uint32_t slot = hash & (BORE_HASH_TABLE_SIZE - 1);

    /* Linear probing */
    while (idx->file_hash[slot].hash != 0) {
        slot = (slot + 1) & (BORE_HASH_TABLE_SIZE - 1);
    }

    idx->file_hash[slot].hash = hash;
    idx->file_hash[slot].file_idx = file_idx;
}

bore_index_t *bore_index_load(const char *root)
{
    bore_index_t *idx = bore_calloc(1, sizeof(bore_index_t));
    idx->root_path = bore_strdup(root);

    char *index_path = get_index_path(root);
    FILE *f = fopen(index_path, "rb");
    free(index_path);

    if (!f) {
        /* No existing index - start fresh */
        idx->magic = BORE_INDEX_MAGIC;
        idx->version = BORE_INDEX_VERSION;
        idx->file_count = 0;
        idx->file_cap = 0;
        idx->files = NULL;
        /* Initialize hash table for new entries */
        idx->file_hash = bore_calloc(BORE_HASH_TABLE_SIZE, sizeof(bore_file_hash_t));
        return idx;
    }

    /* Read header */
    if (fread(&idx->magic, sizeof(uint32_t), 1, f) != 1 ||
        fread(&idx->version, sizeof(uint32_t), 1, f) != 1 ||
        fread(&idx->file_count, sizeof(uint32_t), 1, f) != 1) {
        goto error;
    }

    /* Validate header */
    if (idx->magic != BORE_INDEX_MAGIC || idx->version != BORE_INDEX_VERSION) {
        /* Wrong version - start fresh */
        idx->file_count = 0;
        idx->files = NULL;
        idx->df_table = NULL;
        idx->df_count = 0;
        idx->total_docs = 0;
        idx->files_seen = 0;
        fclose(f);
        return idx;
    }

    /* Read TF-IDF header */
    if (fread(&idx->df_count, sizeof(uint32_t), 1, f) != 1) goto error;
    if (fread(&idx->total_docs, sizeof(uint32_t), 1, f) != 1) goto error;
    if (fread(&idx->files_seen, sizeof(uint32_t), 1, f) != 1) goto error;

    /* Read TF-IDF document frequency table */
    if (idx->df_count > 0) {
        idx->df_table = bore_calloc(BORE_MAX_DF_ENTRIES, sizeof(bore_df_entry_t));
        for (uint32_t i = 0; i < idx->df_count; i++) {
            uint16_t term_len;
            if (fread(&term_len, sizeof(uint16_t), 1, f) != 1) goto error;
            if (term_len >= BORE_MAX_WORD) goto error;
            if (fread(idx->df_table[i].term, 1, term_len, f) != term_len) goto error;
            idx->df_table[i].term[term_len] = '\0';
            if (fread(&idx->df_table[i].doc_count, sizeof(uint32_t), 1, f) != 1) goto error;
        }
    }

    /* Read file entries */
    if (idx->file_count > 0) {
        /* Set capacity to loaded count (will grow if needed) */
        idx->file_cap = idx->file_count;
        idx->files = bore_calloc(idx->file_cap, sizeof(bore_file_entry_t));

        for (uint32_t i = 0; i < idx->file_count; i++) {
            bore_file_entry_t *entry = &idx->files[i];

            /* Read path */
            uint16_t path_len;
            if (fread(&path_len, sizeof(uint16_t), 1, f) != 1) goto error;
            if (path_len >= BORE_MAX_PATH) goto error;
            if (fread(entry->path, 1, path_len, f) != path_len) goto error;
            entry->path[path_len] = '\0';

            /* Read metadata */
            if (fread(&entry->mtime, sizeof(uint64_t), 1, f) != 1) goto error;
            if (fread(&entry->size, sizeof(uint64_t), 1, f) != 1) goto error;
            if (fread(&entry->hash, sizeof(uint32_t), 1, f) != 1) goto error;
            if (fread(&entry->token_count, sizeof(int), 1, f) != 1) goto error;

            /* Read tokens */
            if (entry->token_count > 0) {
                entry->tokens = bore_malloc((size_t)entry->token_count * sizeof(bore_token_t));
                for (int t = 0; t < entry->token_count; t++) {
                    bore_token_t *tok = &entry->tokens[t];

                    uint16_t word_len;
                    if (fread(&word_len, sizeof(uint16_t), 1, f) != 1) goto error;
                    if (word_len >= BORE_MAX_WORD) goto error;
                    if (fread(tok->word, 1, word_len, f) != word_len) goto error;
                    tok->word[word_len] = '\0';

                    uint32_t ln, cl;
                    if (fread(&ln, sizeof(uint32_t), 1, f) != 1) goto error;
                    if (fread(&cl, sizeof(uint32_t), 1, f) != 1) goto error;
                    tok->line = (int)ln;
                    tok->col = (int)cl;
                }
            }
        }
    }

    fclose(f);

    /* Build hash table for fast lookups */
    rebuild_file_hash(idx);

    return idx;

error:
    fclose(f);
    bore_index_free(idx);
    return bore_index_load(root);  /* Start fresh on error */
}

int bore_index_save(bore_index_t *idx)
{
    if (!idx || !idx->root_path) return -1;

    if (!ensure_index_dir(idx->root_path)) {
        bore_warn("cannot create index directory");
        return -1;
    }

    char *index_path = get_index_path(idx->root_path);
    FILE *f = fopen(index_path, "wb");
    free(index_path);

    if (!f) {
        bore_warn("cannot write index file");
        return -1;
    }

    /* Write header */
    fwrite(&idx->magic, sizeof(uint32_t), 1, f);
    fwrite(&idx->version, sizeof(uint32_t), 1, f);
    fwrite(&idx->file_count, sizeof(uint32_t), 1, f);

    /* Write TF-IDF header */
    fwrite(&idx->df_count, sizeof(uint32_t), 1, f);
    fwrite(&idx->total_docs, sizeof(uint32_t), 1, f);
    fwrite(&idx->files_seen, sizeof(uint32_t), 1, f);

    /* Write TF-IDF document frequency table */
    for (uint32_t i = 0; i < idx->df_count; i++) {
        uint16_t term_len = (uint16_t)(strlen(idx->df_table[i].term) + 1);
        fwrite(&term_len, sizeof(uint16_t), 1, f);
        fwrite(idx->df_table[i].term, 1, term_len, f);
        fwrite(&idx->df_table[i].doc_count, sizeof(uint32_t), 1, f);
    }

    /* Write file entries */
    for (uint32_t i = 0; i < idx->file_count; i++) {
        bore_file_entry_t *entry = &idx->files[i];

        /* Write path */
        uint16_t path_len = (uint16_t)(strlen(entry->path) + 1);
        fwrite(&path_len, sizeof(uint16_t), 1, f);
        fwrite(entry->path, 1, path_len, f);

        /* Write metadata */
        fwrite(&entry->mtime, sizeof(uint64_t), 1, f);
        fwrite(&entry->size, sizeof(uint64_t), 1, f);
        fwrite(&entry->hash, sizeof(uint32_t), 1, f);
        fwrite(&entry->token_count, sizeof(int), 1, f);

        /* Write tokens */
        for (int t = 0; t < entry->token_count; t++) {
            const bore_token_t *tok = &entry->tokens[t];

            uint16_t word_len = (uint16_t)(strlen(tok->word) + 1);
            fwrite(&word_len, sizeof(uint16_t), 1, f);
            fwrite(tok->word, 1, word_len, f);

            uint32_t ln = (uint32_t)tok->line;
            uint32_t cl = (uint32_t)tok->col;
            fwrite(&ln, sizeof(uint32_t), 1, f);
            fwrite(&cl, sizeof(uint32_t), 1, f);
        }
    }

    fclose(f);
    return 0;
}

void bore_index_free(bore_index_t *idx)
{
    if (!idx) return;

    free(idx->root_path);

    if (idx->files) {
        for (uint32_t i = 0; i < idx->file_count; i++) {
            free(idx->files[i].tokens);
        }
        free(idx->files);
    }

    free(idx->file_hash);
    free(idx->df_table);
    free(idx);
}

bore_file_entry_t *bore_index_get_file(bore_index_t *idx, const char *path)
{
    if (!idx || !path) return NULL;

    /* Use hash table if available */
    if (idx->file_hash) {
        uint32_t hash = bore_hash_string(path);
        if (hash == 0) hash = 1;

        uint32_t slot = hash & (BORE_HASH_TABLE_SIZE - 1);
        uint32_t start_slot = slot;

        while (idx->file_hash[slot].hash != 0) {
            if (idx->file_hash[slot].hash == hash) {
                uint32_t file_idx = idx->file_hash[slot].file_idx;
                if (strcmp(idx->files[file_idx].path, path) == 0) {
                    return &idx->files[file_idx];
                }
            }
            slot = (slot + 1) & (BORE_HASH_TABLE_SIZE - 1);
            if (slot == start_slot) break;  /* Table full */
        }
        return NULL;
    }

    /* Fallback to linear search */
    for (uint32_t i = 0; i < idx->file_count; i++) {
        if (strcmp(idx->files[i].path, path) == 0) {
            return &idx->files[i];
        }
    }
    return NULL;
}

int bore_index_update_file(bore_index_t *idx, const char *path)
{
    if (!idx || !path) return -1;

    /* Check if file exists and get current stats */
    uint64_t mtime = bore_file_mtime(path);
    uint64_t size = bore_file_size(path);
    if (mtime == 0) return -1;

    /* Find or create entry */
    bore_file_entry_t *entry = bore_index_get_file(idx, path);

    if (entry) {
        /* Check if still valid */
        if (entry->mtime == mtime && entry->size == size) {
            return 0;  /* Still valid */
        }
        /* Invalidate - need to re-tokenize */
        free(entry->tokens);
        entry->tokens = NULL;
        entry->token_count = 0;
    } else {
        /* Grow files array if needed */
        if (idx->file_count >= idx->file_cap) {
            idx->file_cap = idx->file_cap ? idx->file_cap * 2 : 256;
            idx->files = bore_realloc(idx->files,
                                       idx->file_cap * sizeof(bore_file_entry_t));
        }

        /* Add new entry */
        uint32_t new_idx = idx->file_count++;
        entry = &idx->files[new_idx];
        memset(entry, 0, sizeof(bore_file_entry_t));
        strncpy(entry->path, path, BORE_MAX_PATH - 1);

        /* Add to hash table */
        if (idx->file_hash) {
            hash_table_insert(idx, new_idx);
        }
    }

    /* Update entry */
    entry->mtime = mtime;
    entry->size = size;
    entry->token_count = tokenize_file(path, &entry->tokens);

    return 1;  /* Updated */
}

/*
 * Update document frequency table with unique terms from a file.
 * terms should be an array of unique, lowercased terms.
 */
void bore_index_update_df(bore_index_t *idx, const char **terms, int term_count)
{
    if (!idx || !terms || term_count <= 0) return;

    /* Allocate df_table if needed */
    if (!idx->df_table) {
        idx->df_table = bore_calloc(BORE_MAX_DF_ENTRIES, sizeof(bore_df_entry_t));
        idx->df_count = 0;
    }

    /* Increment total_docs */
    idx->total_docs++;

    /* Update document frequency for each term */
    for (int i = 0; i < term_count; i++) {
        const char *term = terms[i];
        if (!term || !*term) continue;

        /* Search for existing entry */
        bool found = false;
        for (uint32_t j = 0; j < idx->df_count; j++) {
            if (strcmp(idx->df_table[j].term, term) == 0) {
                idx->df_table[j].doc_count++;
                found = true;
                break;
            }
        }

        /* Add new entry if not found and space available */
        if (!found && idx->df_count < BORE_MAX_DF_ENTRIES) {
            strncpy(idx->df_table[idx->df_count].term, term, BORE_MAX_WORD - 1);
            idx->df_table[idx->df_count].term[BORE_MAX_WORD - 1] = '\0';
            idx->df_table[idx->df_count].doc_count = 1;
            idx->df_count++;
        }
    }
}

/*
 * Get document frequency for a term.
 * Returns 0 if term not found in index.
 */
uint32_t bore_index_get_df(const bore_index_t *idx, const char *term)
{
    if (!idx || !idx->df_table || !term) return 0;

    for (uint32_t i = 0; i < idx->df_count; i++) {
        if (strcmp(idx->df_table[i].term, term) == 0) {
            return idx->df_table[i].doc_count;
        }
    }
    return 0;
}

/*
 * Get index coverage ratio.
 * Returns total_docs / files_seen, or 0 if no files seen.
 */
double bore_index_coverage(const bore_index_t *idx)
{
    if (!idx || idx->files_seen == 0) return 0.0;
    return (double)idx->total_docs / (double)idx->files_seen;
}

/*
 * Increment files_seen counter.
 */
void bore_index_file_seen(bore_index_t *idx)
{
    if (idx) idx->files_seen++;
}
