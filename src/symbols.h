/*
 * symbols.h - Symbol table and call graph for bore
 */

#ifndef BORE_SYMBOLS_H
#define BORE_SYMBOLS_H

#include <stdbool.h>
#include <stdio.h>
#include "patterns.h"  /* For bore_lang_t */

/* Symbol kinds */
typedef enum {
    BORE_SYM_UNKNOWN = 0,
    BORE_SYM_FUNCTION,
    BORE_SYM_METHOD,
    BORE_SYM_CLASS,
    BORE_SYM_STRUCT,
    BORE_SYM_INTERFACE,
    BORE_SYM_VARIABLE,
    BORE_SYM_CONSTANT,
    BORE_SYM_TYPE,
    BORE_SYM_MODULE,
    BORE_SYM_COUNT
} bore_sym_kind_t;

/* Symbol definition */
typedef struct bore_symbol {
    char *name;              /* Simple name (e.g., "myFunc") */
    char *qualified_name;    /* Full name (e.g., "pkg.Class.myFunc") */
    bore_sym_kind_t kind;
    bore_lang_t lang;

    /* Location */
    char *file_path;
    int def_line;
    int def_col;

    /* Relationships */
    struct bore_symbol *parent;      /* Enclosing scope (class, module) */
    struct bore_symbol **children;   /* Contained symbols */
    int child_count;
    int child_cap;

    /* For hash table chaining */
    struct bore_symbol *next;
} bore_symbol_t;

/* Call edge (caller -> callee) */
typedef struct bore_call_edge {
    bore_symbol_t *caller;
    bore_symbol_t *callee;
    char *file_path;
    int line;
    int col;

    /* For list chaining */
    struct bore_call_edge *next;
} bore_call_edge_t;

/* Import edge (importer imports imported) */
typedef struct bore_import_edge {
    char *importer_path;     /* File that imports */
    char *imported_name;     /* Module/package name */
    char *imported_path;     /* Resolved file path (if known) */
    int line;

    struct bore_import_edge *next;
} bore_import_edge_t;

/* Symbol index */
typedef struct {
    /* Symbol hash table */
    bore_symbol_t **symbols;
    int symbol_count;
    int symbol_cap;

    /* Call graph edges */
    bore_call_edge_t *call_edges;
    int call_edge_count;

    /* Import graph edges */
    bore_import_edge_t *import_edges;
    int import_edge_count;

    /* File metadata for incremental updates */
    struct {
        char *path;
        long mtime;
        int symbol_count;
    } *files;
    int file_count;
    int file_cap;

    /* Index file path */
    char *index_path;
} bore_symbol_index_t;

/* ============================================================================
 * Symbol Index API
 * ============================================================================ */

/* Create a new symbol index */
bore_symbol_index_t *bore_index_new(void);

/* Free symbol index */
void bore_index_free(bore_symbol_index_t *idx);

/* Build/update index for a directory */
int bore_index_build(bore_symbol_index_t *idx, const char *path, bool force);

/* Save index to disk (.bore/symbols.idx) */
int bore_index_save(bore_symbol_index_t *idx, const char *base_path);

/* Load index from disk */
bore_symbol_index_t *bore_index_load(const char *base_path);

/* ============================================================================
 * Symbol Lookup API
 * ============================================================================ */

/* Find symbol by name (may return multiple matches) */
bore_symbol_t **bore_index_find(bore_symbol_index_t *idx, const char *name,
                                 int *count);

/* Find symbol by qualified name */
bore_symbol_t *bore_index_find_qualified(bore_symbol_index_t *idx,
                                          const char *qualified_name);

/* ============================================================================
 * Call Graph API
 * ============================================================================ */

/* Get functions that call this function */
bore_call_edge_t **bore_index_callers(bore_symbol_index_t *idx,
                                       const char *func_name, int *count);

/* Get functions called by this function */
bore_call_edge_t **bore_index_calls(bore_symbol_index_t *idx,
                                     const char *func_name, int *count);

/* ============================================================================
 * Import Graph API
 * ============================================================================ */

/* Get imports for a file */
bore_import_edge_t **bore_index_imports(bore_symbol_index_t *idx,
                                         const char *file_path, int *count);

/* Get files that import a module */
bore_import_edge_t **bore_index_imported_by(bore_symbol_index_t *idx,
                                             const char *module_name, int *count);

/* ============================================================================
 * Hierarchy API
 * ============================================================================ */

/* Print module/class hierarchy */
void bore_index_print_hierarchy(bore_symbol_index_t *idx, FILE *out);

/* Print module/class hierarchy filtered to specific files */
void bore_index_print_hierarchy_filtered(bore_symbol_index_t *idx, FILE *out,
                                          const char **filters, int filter_count);

/* Get symbol kind name */
const char *bore_sym_kind_name(bore_sym_kind_t kind);

/* ============================================================================
 * Symbol Extraction (internal)
 * ============================================================================ */

/* Extract symbols from a file */
int bore_extract_symbols(const char *path, bore_symbol_index_t *idx);

#endif /* BORE_SYMBOLS_H */
