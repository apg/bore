/*
 * symbols.c - Symbol table and call graph implementation
 *
 * Uses tree-sitter AST-based extraction for accurate symbol detection.
 * Falls back to heuristics when tree-sitter is unavailable for a language.
 */

#include "bore.h"
#include "symbols.h"
#include "patterns.h"
#include "ts_extract.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>

/* Hash table size */
#define SYMBOL_HASH_SIZE 4096

/* Hash function for symbol names */
static unsigned int hash_name(const char *name)
{
    unsigned int hash = 5381;
    int c;
    while ((c = (unsigned char)*name++)) {
        hash = ((hash << 5) + hash) + (unsigned int)c;
    }
    return hash % SYMBOL_HASH_SIZE;
}

/* Create new symbol */
static bore_symbol_t *symbol_new(const char *name, bore_sym_kind_t kind,
                                  const char *file_path, int line)
{
    bore_symbol_t *sym = bore_calloc(1, sizeof(*sym));
    sym->name = bore_strdup(name);
    sym->kind = kind;
    sym->file_path = bore_strdup(file_path);
    sym->def_line = line;
    return sym;
}

/* Free symbol */
static void symbol_free(bore_symbol_t *sym)
{
    if (!sym) return;
    free(sym->name);
    free(sym->qualified_name);
    free(sym->file_path);
    free(sym->children);
    free(sym);
}

bore_symbol_index_t *bore_index_new(void)
{
    bore_symbol_index_t *idx = bore_calloc(1, sizeof(*idx));
    idx->symbol_cap = SYMBOL_HASH_SIZE;
    idx->symbols = bore_calloc((size_t)idx->symbol_cap, sizeof(bore_symbol_t *));
    return idx;
}

void bore_index_free(bore_symbol_index_t *idx)
{
    if (!idx) return;

    /* Free symbols */
    for (int i = 0; i < idx->symbol_cap; i++) {
        bore_symbol_t *sym = idx->symbols[i];
        while (sym) {
            bore_symbol_t *next = sym->next;
            symbol_free(sym);
            sym = next;
        }
    }
    free(idx->symbols);

    /* Free call edges */
    bore_call_edge_t *edge = idx->call_edges;
    while (edge) {
        bore_call_edge_t *next = edge->next;
        free(edge->file_path);
        free(edge);
        edge = next;
    }

    /* Free import edges */
    bore_import_edge_t *imp = idx->import_edges;
    while (imp) {
        bore_import_edge_t *next = imp->next;
        free(imp->importer_path);
        free(imp->imported_name);
        free(imp->imported_path);
        free(imp);
        imp = next;
    }

    /* Free file metadata */
    for (int i = 0; i < idx->file_count; i++) {
        free(idx->files[i].path);
    }
    free(idx->files);

    free(idx->index_path);
    free(idx);
}

/* Add symbol to index */
static void index_add_symbol(bore_symbol_index_t *idx, bore_symbol_t *sym)
{
    unsigned int h = hash_name(sym->name);
    sym->next = idx->symbols[h];
    idx->symbols[h] = sym;
    idx->symbol_count++;
}

/* Find first symbol by name (internal helper for loading) */
static bore_symbol_t *find_symbol_by_name(bore_symbol_index_t *idx, const char *name)
{
    unsigned int h = hash_name(name);
    for (bore_symbol_t *sym = idx->symbols[h]; sym; sym = sym->next) {
        if (strcmp(sym->name, name) == 0) {
            return sym;
        }
    }
    return NULL;
}

/* Add call edge to index */
static void index_add_call_edge(bore_symbol_index_t *idx,
                                 bore_symbol_t *caller, bore_symbol_t *callee,
                                 const char *file_path, int line)
{
    bore_call_edge_t *edge = bore_calloc(1, sizeof(*edge));
    edge->caller = caller;
    edge->callee = callee;
    edge->file_path = bore_strdup(file_path);
    edge->line = line;
    edge->next = idx->call_edges;
    idx->call_edges = edge;
    idx->call_edge_count++;
}

/* Add import edge to index */
static void index_add_import_edge(bore_symbol_index_t *idx,
                                   const char *importer, const char *imported,
                                   int line)
{
    bore_import_edge_t *edge = bore_calloc(1, sizeof(*edge));
    edge->importer_path = bore_strdup(importer);
    edge->imported_name = bore_strdup(imported);
    edge->line = line;
    edge->next = idx->import_edges;
    idx->import_edges = edge;
    idx->import_edge_count++;
}

/* Skip whitespace */
static const char *skip_ws(const char *p)
{
    while (*p && (*p == ' ' || *p == '\t')) p++;
    return p;
}

/* Check if char is identifier character */
static bool is_ident_char(int c)
{
    return isalnum(c) || c == '_';
}

/* Extract identifier starting at p */
static char *extract_ident(const char *p, const char **end)
{
    const char *start = p;
    while (is_ident_char((unsigned char)*p)) p++;
    if (p == start) {
        *end = p;
        return NULL;
    }
    *end = p;
    return bore_strndup(start, (size_t)(p - start));
}

/* Extract function definition */
static bore_symbol_t *extract_func_def_c(const char *line, int line_num,
                                          const char *file_path)
{
    const char *p = skip_ws(line);

    /* Skip modifiers: static, inline, etc. */
    const char *modifiers[] = { "static", "inline", "extern", "const", NULL };
    for (int i = 0; modifiers[i]; i++) {
        size_t len = strlen(modifiers[i]);
        if (strncmp(p, modifiers[i], len) == 0 && !is_ident_char((unsigned char)p[len])) {
            p = skip_ws(p + len);
            i = -1;  /* Restart check */
        }
    }

    /* Skip return type */
    const char *end;
    char *type = extract_ident(p, &end);
    if (!type) return NULL;
    free(type);
    p = skip_ws(end);

    /* Skip pointer markers */
    while (*p == '*') p = skip_ws(p + 1);

    /* Get function name */
    char *name = extract_ident(p, &end);
    if (!name) return NULL;
    p = end;

    /* Reject keywords that look like function names */
    static const char *keywords[] = {
        "if", "else", "while", "for", "switch", "case", "do",
        "return", "sizeof", "typeof", "break", "continue", "goto",
        NULL
    };
    for (const char **kw = keywords; *kw; kw++) {
        if (strcmp(name, *kw) == 0) {
            free(name);
            return NULL;
        }
    }

    /* Must be followed by '(' */
    p = skip_ws(p);
    if (*p != '(') {
        free(name);
        return NULL;
    }

    /* Check for opening brace (definition) vs semicolon (declaration)
     * Also accept lines ending with ) for brace-on-next-line style */
    const char *rest = p;
    int paren_depth = 0;
    bool found_close_paren = false;
    while (*rest) {
        if (*rest == '(') paren_depth++;
        else if (*rest == ')') {
            paren_depth--;
            if (paren_depth == 0) found_close_paren = true;
        }
        else if (paren_depth == 0) {
            if (*rest == '{') {
                /* This is a definition - brace on same line */
                bore_symbol_t *sym = symbol_new(name, BORE_SYM_FUNCTION,
                                                file_path, line_num);
                free(name);
                return sym;
            }
            if (*rest == ';') {
                /* This is a declaration, not definition */
                free(name);
                return NULL;
            }
        }
        rest++;
    }

    /* If line ends with ), it's likely a definition with brace on next line */
    if (found_close_paren) {
        bore_symbol_t *sym = symbol_new(name, BORE_SYM_FUNCTION,
                                        file_path, line_num);
        free(name);
        return sym;
    }

    free(name);
    return NULL;
}

/* Extract class/struct definition */
static bore_symbol_t *extract_class_def(const char *line, int line_num,
                                         const char *file_path, bore_lang_t lang)
{
    const char *p = skip_ws(line);
    bore_sym_kind_t kind = BORE_SYM_CLASS;

    /* Check for class/struct keyword */
    if (strncmp(p, "class", 5) == 0 && !is_ident_char((unsigned char)p[5])) {
        p = skip_ws(p + 5);
        kind = BORE_SYM_CLASS;
    } else if (strncmp(p, "struct", 6) == 0 && !is_ident_char((unsigned char)p[6])) {
        p = skip_ws(p + 6);
        kind = BORE_SYM_STRUCT;
    } else if (strncmp(p, "interface", 9) == 0 && !is_ident_char((unsigned char)p[9])) {
        p = skip_ws(p + 9);
        kind = BORE_SYM_INTERFACE;
    } else {
        return NULL;
    }

    /* Get name */
    const char *end;
    char *name = extract_ident(p, &end);
    if (!name) return NULL;

    bore_symbol_t *sym = symbol_new(name, kind, file_path, line_num);
    free(name);
    return sym;
}

/* Extract Go function definition */
static bore_symbol_t *extract_func_def_go(const char *line, int line_num,
                                           const char *file_path)
{
    const char *p = skip_ws(line);

    /* func NAME(...) or func (receiver) NAME(...) */
    if (strncmp(p, "func", 4) != 0 || is_ident_char((unsigned char)p[4])) {
        return NULL;
    }
    p = skip_ws(p + 4);

    /* Skip receiver if present */
    if (*p == '(') {
        while (*p && *p != ')') p++;
        if (*p == ')') p++;
        p = skip_ws(p);
    }

    /* Get function name */
    const char *end;
    char *name = extract_ident(p, &end);
    if (!name) return NULL;

    bore_symbol_t *sym = symbol_new(name, BORE_SYM_FUNCTION, file_path, line_num);
    free(name);
    return sym;
}

/* Extract Python function/class definition */
static bore_symbol_t *extract_def_python(const char *line, int line_num,
                                          const char *file_path)
{
    const char *p = skip_ws(line);
    bore_sym_kind_t kind;

    if (strncmp(p, "def", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
        p = skip_ws(p + 3);
        kind = BORE_SYM_FUNCTION;
    } else if (strncmp(p, "class", 5) == 0 && !is_ident_char((unsigned char)p[5])) {
        p = skip_ws(p + 5);
        kind = BORE_SYM_CLASS;
    } else {
        return NULL;
    }

    const char *end;
    char *name = extract_ident(p, &end);
    if (!name) return NULL;

    bore_symbol_t *sym = symbol_new(name, kind, file_path, line_num);
    free(name);
    return sym;
}

/* Extract JS/TS function/class definition */
static bore_symbol_t *extract_def_js(const char *line, int line_num,
                                      const char *file_path)
{
    const char *p = skip_ws(line);
    bore_sym_kind_t kind;

    /* Skip export */
    if (strncmp(p, "export", 6) == 0 && !is_ident_char((unsigned char)p[6])) {
        p = skip_ws(p + 6);
        if (strncmp(p, "default", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
            p = skip_ws(p + 7);
        }
    }

    /* Skip async */
    if (strncmp(p, "async", 5) == 0 && !is_ident_char((unsigned char)p[5])) {
        p = skip_ws(p + 5);
    }

    if (strncmp(p, "function", 8) == 0 && !is_ident_char((unsigned char)p[8])) {
        p = skip_ws(p + 8);
        kind = BORE_SYM_FUNCTION;
    } else if (strncmp(p, "class", 5) == 0 && !is_ident_char((unsigned char)p[5])) {
        p = skip_ws(p + 5);
        kind = BORE_SYM_CLASS;
    } else {
        return NULL;
    }

    const char *end;
    char *name = extract_ident(p, &end);
    if (!name) return NULL;

    bore_symbol_t *sym = symbol_new(name, kind, file_path, line_num);
    free(name);
    return sym;
}

/* Extract Rust function/struct/impl definition */
static bore_symbol_t *extract_def_rust(const char *line, int line_num,
                                        const char *file_path)
{
    const char *p = skip_ws(line);
    bore_sym_kind_t kind;

    /* Skip pub */
    if (strncmp(p, "pub", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
        p = skip_ws(p + 3);
        /* Skip (crate) etc. */
        if (*p == '(') {
            while (*p && *p != ')') p++;
            if (*p == ')') p++;
            p = skip_ws(p);
        }
    }

    if (strncmp(p, "fn", 2) == 0 && !is_ident_char((unsigned char)p[2])) {
        p = skip_ws(p + 2);
        kind = BORE_SYM_FUNCTION;
    } else if (strncmp(p, "struct", 6) == 0 && !is_ident_char((unsigned char)p[6])) {
        p = skip_ws(p + 6);
        kind = BORE_SYM_STRUCT;
    } else if (strncmp(p, "impl", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
        p = skip_ws(p + 4);
        kind = BORE_SYM_CLASS;  /* Use class for impl blocks */
    } else if (strncmp(p, "trait", 5) == 0 && !is_ident_char((unsigned char)p[5])) {
        p = skip_ws(p + 5);
        kind = BORE_SYM_INTERFACE;
    } else if (strncmp(p, "enum", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
        p = skip_ws(p + 4);
        kind = BORE_SYM_TYPE;
    } else if (strncmp(p, "type", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
        p = skip_ws(p + 4);
        kind = BORE_SYM_TYPE;
    } else {
        return NULL;
    }

    const char *end;
    char *name = extract_ident(p, &end);
    if (!name) return NULL;

    bore_symbol_t *sym = symbol_new(name, kind, file_path, line_num);
    free(name);
    return sym;
}

/* Extract OCaml/SML definition */
static bore_symbol_t *extract_def_ml(const char *line, int line_num,
                                      const char *file_path)
{
    const char *p = skip_ws(line);
    bore_sym_kind_t kind;

    /* Skip comments */
    if (strncmp(p, "(*", 2) == 0) {
        return NULL;
    }

    /* let NAME or let rec NAME (OCaml function/value) */
    if (strncmp(p, "let", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
        p = skip_ws(p + 3);
        /* Handle "let rec" */
        if (strncmp(p, "rec", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
            p = skip_ws(p + 3);
        }
        const char *end;
        char *name = extract_ident(p, &end);
        if (name) {
            bore_symbol_t *sym = symbol_new(name, BORE_SYM_FUNCTION, file_path, line_num);
            free(name);
            return sym;
        }
        return NULL;
    }

    /* val NAME (SML value) */
    if (strncmp(p, "val", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
        p = skip_ws(p + 3);
        /* Handle "val rec" */
        if (strncmp(p, "rec", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
            p = skip_ws(p + 3);
        }
        const char *end;
        char *name = extract_ident(p, &end);
        if (name) {
            bore_symbol_t *sym = symbol_new(name, BORE_SYM_FUNCTION, file_path, line_num);
            free(name);
            return sym;
        }
        return NULL;
    }

    /* fun NAME (SML function) */
    if (strncmp(p, "fun", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
        p = skip_ws(p + 3);
        const char *end;
        char *name = extract_ident(p, &end);
        if (name) {
            bore_symbol_t *sym = symbol_new(name, BORE_SYM_FUNCTION, file_path, line_num);
            free(name);
            return sym;
        }
        return NULL;
    }

    /* type NAME or datatype NAME */
    if (strncmp(p, "type", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
        p = skip_ws(p + 4);
        kind = BORE_SYM_TYPE;
    } else if (strncmp(p, "datatype", 8) == 0 && !is_ident_char((unsigned char)p[8])) {
        p = skip_ws(p + 8);
        kind = BORE_SYM_TYPE;
    } else if (strncmp(p, "module", 6) == 0 && !is_ident_char((unsigned char)p[6])) {
        /* module NAME or module type NAME (OCaml) */
        p = skip_ws(p + 6);
        if (strncmp(p, "type", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
            p = skip_ws(p + 4);
            kind = BORE_SYM_INTERFACE;
        } else {
            kind = BORE_SYM_MODULE;
        }
    } else if (strncmp(p, "structure", 9) == 0 && !is_ident_char((unsigned char)p[9])) {
        /* structure NAME (SML) */
        p = skip_ws(p + 9);
        kind = BORE_SYM_MODULE;
    } else if (strncmp(p, "signature", 9) == 0 && !is_ident_char((unsigned char)p[9])) {
        /* signature NAME (SML) */
        p = skip_ws(p + 9);
        kind = BORE_SYM_INTERFACE;
    } else if (strncmp(p, "functor", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
        /* functor NAME (SML) */
        p = skip_ws(p + 7);
        kind = BORE_SYM_MODULE;
    } else if (strncmp(p, "exception", 9) == 0 && !is_ident_char((unsigned char)p[9])) {
        /* exception NAME */
        p = skip_ws(p + 9);
        kind = BORE_SYM_TYPE;
    } else if (strncmp(p, "class", 5) == 0 && !is_ident_char((unsigned char)p[5])) {
        /* class NAME (OCaml) */
        p = skip_ws(p + 5);
        /* Skip "type" for "class type" */
        if (strncmp(p, "type", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
            p = skip_ws(p + 4);
        }
        /* Skip "virtual" for "class virtual" */
        if (strncmp(p, "virtual", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
            p = skip_ws(p + 7);
        }
        kind = BORE_SYM_CLASS;
    } else {
        return NULL;
    }

    const char *end;
    char *name = extract_ident(p, &end);
    if (name) {
        bore_symbol_t *sym = symbol_new(name, kind, file_path, line_num);
        free(name);
        return sym;
    }

    return NULL;
}

/* Extract function calls from a line (heuristic for languages without tree-sitter) */
static void extract_calls(const char *line, int line_num, const char *file_path,
                          bore_symbol_t *current_func, bore_symbol_index_t *idx,
                          bore_lang_t lang)
{
    (void)lang;  /* unused - kept for API compatibility */
    if (!current_func) return;

    const char *p = line;
    while (*p) {
        /* Skip strings and comments */
        if (*p == '"' || *p == '\'') {
            char quote = *p++;
            while (*p && *p != quote) {
                if (*p == '\\' && *(p + 1)) p++;
                p++;
            }
            if (*p) p++;
            continue;
        }
        if (*p == '/' && *(p + 1) == '/') break;  /* Line comment */
        if (*p == '/' && *(p + 1) == '*') {
            p += 2;
            while (*p && !(*p == '*' && *(p + 1) == '/')) p++;
            if (*p) p += 2;
            continue;
        }

        /* Look for identifier followed by '(' */
        if (is_ident_char((unsigned char)*p)) {
            const char *start = p;
            while (is_ident_char((unsigned char)*p)) p++;
            const char *end = p;

            /* Skip whitespace */
            while (*p == ' ' || *p == '\t') p++;

            /* Check for '(' */
            if (*p == '(' && end > start) {
                char *callee_name = bore_strndup(start, (size_t)(end - start));

                /* Skip keywords */
                const char *keywords[] = {
                    "if", "while", "for", "switch", "return", "sizeof",
                    "typeof", "instanceof", "new", "delete", "throw",
                    NULL
                };
                bool is_keyword = false;
                for (int i = 0; keywords[i]; i++) {
                    if (strcmp(callee_name, keywords[i]) == 0) {
                        is_keyword = true;
                        break;
                    }
                }

                if (!is_keyword) {
                    /* Find or create callee symbol */
                    bore_symbol_t *callee = NULL;
                    unsigned int h = hash_name(callee_name);
                    for (bore_symbol_t *s = idx->symbols[h]; s; s = s->next) {
                        if (strcmp(s->name, callee_name) == 0 &&
                            s->kind == BORE_SYM_FUNCTION) {
                            callee = s;
                            break;
                        }
                    }

                    if (!callee) {
                        /* Create placeholder symbol */
                        callee = symbol_new(callee_name, BORE_SYM_FUNCTION, "", 0);
                        index_add_symbol(idx, callee);
                    }

                    index_add_call_edge(idx, current_func, callee, file_path, line_num);
                }

                free(callee_name);
            }
            continue;
        }

        p++;
    }
}

/* Extract import statements */
static void extract_imports(const char *line, int line_num, const char *file_path,
                            bore_symbol_index_t *idx, bore_lang_t lang)
{
    const char *p = skip_ws(line);

    switch (lang) {
    case BORE_LANG_C:
    case BORE_LANG_CPP:
        /* #include "..." or #include <...> */
        if (*p == '#') {
            p = skip_ws(p + 1);
            if (strncmp(p, "include", 7) == 0) {
                p = skip_ws(p + 7);
                if (*p == '"' || *p == '<') {
                    char end_char = (*p == '"') ? '"' : '>';
                    p++;
                    const char *start = p;
                    while (*p && *p != end_char) p++;
                    if (p > start) {
                        char *name = bore_strndup(start, (size_t)(p - start));
                        index_add_import_edge(idx, file_path, name, line_num);
                        free(name);
                    }
                }
            }
        }
        break;

    case BORE_LANG_GO:
        /* import "pkg" or import ( "pkg1" ... ) */
        if (strncmp(p, "import", 6) == 0 && !is_ident_char((unsigned char)p[6])) {
            p = skip_ws(p + 6);
            if (*p == '"') {
                p++;
                const char *start = p;
                while (*p && *p != '"') p++;
                if (p > start) {
                    char *name = bore_strndup(start, (size_t)(p - start));
                    index_add_import_edge(idx, file_path, name, line_num);
                    free(name);
                }
            }
        }
        break;

    case BORE_LANG_PYTHON:
        /* import X or from X import Y */
        if (strncmp(p, "import", 6) == 0 && !is_ident_char((unsigned char)p[6])) {
            p = skip_ws(p + 6);
            const char *end;
            char *name = extract_ident(p, &end);
            if (name) {
                index_add_import_edge(idx, file_path, name, line_num);
                free(name);
            }
        } else if (strncmp(p, "from", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
            p = skip_ws(p + 4);
            const char *end;
            char *name = extract_ident(p, &end);
            if (name) {
                index_add_import_edge(idx, file_path, name, line_num);
                free(name);
            }
        }
        break;

    case BORE_LANG_JAVASCRIPT:
    case BORE_LANG_TYPESCRIPT:
        /* import ... from 'module' or require('module') */
        if (strncmp(p, "import", 6) == 0) {
            /* Find 'from' followed by string */
            const char *from = strstr(line, "from");
            if (from) {
                from = skip_ws(from + 4);
                if (*from == '"' || *from == '\'') {
                    char quote = *from++;
                    const char *start = from;
                    while (*from && *from != quote) from++;
                    if (from > start) {
                        char *name = bore_strndup(start, (size_t)(from - start));
                        index_add_import_edge(idx, file_path, name, line_num);
                        free(name);
                    }
                }
            }
        }
        break;

    case BORE_LANG_RUST:
        /* use crate::module; */
        if (strncmp(p, "use", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
            p = skip_ws(p + 3);
            const char *start = p;
            while (*p && *p != ';' && *p != '{') p++;
            if (p > start) {
                char *name = bore_strndup(start, (size_t)(p - start));
                /* Trim whitespace */
                size_t len = strlen(name);
                while (len > 0 && (name[len-1] == ' ' || name[len-1] == '\t')) {
                    name[--len] = '\0';
                }
                index_add_import_edge(idx, file_path, name, line_num);
                free(name);
            }
        }
        break;

    case BORE_LANG_OCAML:
        /* open Module or include Module */
        if (strncmp(p, "open", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
            p = skip_ws(p + 4);
            const char *end;
            char *name = extract_ident(p, &end);
            if (name) {
                index_add_import_edge(idx, file_path, name, line_num);
                free(name);
            }
        } else if (strncmp(p, "include", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
            p = skip_ws(p + 7);
            const char *end;
            char *name = extract_ident(p, &end);
            if (name) {
                index_add_import_edge(idx, file_path, name, line_num);
                free(name);
            }
        }
        break;

    case BORE_LANG_UNKNOWN:
    case BORE_LANG_JAVA:
    case BORE_LANG_RUBY:
    case BORE_LANG_PHP:
    case BORE_LANG_SWIFT:
    case BORE_LANG_KOTLIN:
    case BORE_LANG_SCALA:
    case BORE_LANG_LUA:
    case BORE_LANG_SHELL:
    case BORE_LANG_CSHARP:
    case BORE_LANG_ELIXIR:
    case BORE_LANG_HASKELL:
    case BORE_LANG_ZIG:
    case BORE_LANG_COUNT:
    default:
        break;
    }
}

/* Heuristic-based extraction (fallback) */
static int bore_extract_symbols_heuristic(const char *path, bore_symbol_index_t *idx)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;

    bore_lang_t lang = bore_detect_language(path);
    bore_symbol_t *current_func = NULL;
    int brace_depth = 0;

    char linebuf[BORE_MAX_LINE];
    int line_num = 0;

    while (fgets(linebuf, sizeof(linebuf), f)) {
        line_num++;

        /* Remove newline */
        size_t len = strlen(linebuf);
        if (len > 0 && linebuf[len-1] == '\n') linebuf[len-1] = '\0';

        /* Track brace depth for scope */
        for (const char *p = linebuf; *p; p++) {
            if (*p == '{') brace_depth++;
            else if (*p == '}') {
                brace_depth--;
                if (brace_depth == 0 && current_func) {
                    current_func = NULL;  /* Exit function scope */
                }
            }
        }

        /* Extract imports */
        extract_imports(linebuf, line_num, path, idx, lang);

        /* Extract symbols based on language */
        bore_symbol_t *sym = NULL;

        switch (lang) {
        case BORE_LANG_C:
        case BORE_LANG_CPP:
            sym = extract_func_def_c(linebuf, line_num, path);
            if (!sym) sym = extract_class_def(linebuf, line_num, path, lang);
            break;

        case BORE_LANG_GO:
            sym = extract_func_def_go(linebuf, line_num, path);
            if (!sym) sym = extract_class_def(linebuf, line_num, path, lang);
            break;

        case BORE_LANG_PYTHON:
            sym = extract_def_python(linebuf, line_num, path);
            break;

        case BORE_LANG_JAVASCRIPT:
        case BORE_LANG_TYPESCRIPT:
            sym = extract_def_js(linebuf, line_num, path);
            break;

        case BORE_LANG_RUST:
            sym = extract_def_rust(linebuf, line_num, path);
            break;

        case BORE_LANG_OCAML:
            sym = extract_def_ml(linebuf, line_num, path);
            break;

        case BORE_LANG_UNKNOWN:
        case BORE_LANG_JAVA:
        case BORE_LANG_RUBY:
        case BORE_LANG_PHP:
        case BORE_LANG_SWIFT:
        case BORE_LANG_KOTLIN:
        case BORE_LANG_SCALA:
        case BORE_LANG_LUA:
        case BORE_LANG_SHELL:
        case BORE_LANG_CSHARP:
        case BORE_LANG_ELIXIR:
        case BORE_LANG_HASKELL:
        case BORE_LANG_ZIG:
        case BORE_LANG_COUNT:
        default:
            /* Try generic patterns */
            sym = extract_class_def(linebuf, line_num, path, lang);
            break;
        }

        if (sym) {
            index_add_symbol(idx, sym);
            if (sym->kind == BORE_SYM_FUNCTION || sym->kind == BORE_SYM_METHOD) {
                current_func = sym;
            }
        }

        /* Extract function calls */
        extract_calls(linebuf, line_num, path, current_func, idx, lang);
    }

    fclose(f);
    return 0;
}

int bore_extract_symbols(const char *path, bore_symbol_index_t *idx)
{
    /* Try tree-sitter extraction first */
    if (bore_ts_extract_symbols(path, idx) == 0) {
        return 0;
    }

    /* Fall back to heuristic extraction */
    return bore_extract_symbols_heuristic(path, idx);
}

/* Check if file has searchable extension */
static bool is_searchable_file(const char *path)
{
    static const char *exts[] = {
        ".c", ".h", ".cc", ".cpp", ".cxx", ".hpp",
        ".go", ".py", ".js", ".jsx", ".ts", ".tsx",
        ".rs", ".java", ".rb", ".php", ".swift",
        ".kt", ".kts", ".scala", ".lua", ".sh", ".bash",
        ".ml", ".mli",
        ".cs",                /* C# */
        ".ex", ".exs",        /* Elixir */
        ".hs", ".lhs",        /* Haskell */
        ".zig",               /* Zig */
        NULL
    };

    const char *dot = strrchr(path, '.');
    if (!dot) return false;

    for (const char **ext = exts; *ext; ext++) {
        if (strcmp(dot, *ext) == 0) return true;
    }
    return false;
}

/* Recursively index a directory */
static int index_directory(bore_symbol_index_t *idx, const char *path)
{
    DIR *dir = opendir(path);
    if (!dir) return -1;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;

        char *fullpath = bore_join_path(path, entry->d_name);

        if (bore_is_directory(fullpath)) {
            /* Skip common non-code directories */
            const char *skip[] = {
                "node_modules", "vendor", "build", "dist", "target",
                ".git", ".svn", ".bore", "__pycache__",
                NULL
            };
            bool should_skip = false;
            for (const char **s = skip; *s; s++) {
                if (strcmp(entry->d_name, *s) == 0) {
                    should_skip = true;
                    break;
                }
            }
            if (!should_skip) {
                index_directory(idx, fullpath);
            }
        } else if (is_searchable_file(fullpath)) {
            bore_extract_symbols(fullpath, idx);
        }

        free(fullpath);
    }

    closedir(dir);
    return 0;
}

int bore_index_build(bore_symbol_index_t *idx, const char *path, bool force)
{
    (void)force;  /* TODO: implement incremental updates */

    /* Initialize tree-sitter extraction */
    bore_ts_init();

    int result;
    if (bore_is_directory(path)) {
        result = index_directory(idx, path);
    } else {
        result = bore_extract_symbols(path, idx);
    }

    /* Cleanup tree-sitter */
    bore_ts_cleanup();

    return result;
}

/* Save index to disk */
int bore_index_save(bore_symbol_index_t *idx, const char *base_path)
{
    /* Create .bore directory */
    char *bore_dir = bore_join_path(base_path, ".bore");
    if (mkdir(bore_dir, 0755) != 0 && errno != EEXIST) {
        free(bore_dir);
        return -1;
    }

    char *idx_path = bore_join_path(bore_dir, "symbols.idx");
    FILE *f = fopen(idx_path, "w");
    if (!f) {
        free(bore_dir);
        free(idx_path);
        return -1;
    }

    /* Write header */
    fprintf(f, "BORE_INDEX_V1\n");
    fprintf(f, "symbols:%d\n", idx->symbol_count);
    fprintf(f, "calls:%d\n", idx->call_edge_count);
    fprintf(f, "imports:%d\n", idx->import_edge_count);

    /* Write symbols */
    for (int i = 0; i < idx->symbol_cap; i++) {
        for (bore_symbol_t *sym = idx->symbols[i]; sym; sym = sym->next) {
            fprintf(f, "S\t%s\t%d\t%s\t%d\n",
                    sym->name, sym->kind, sym->file_path, sym->def_line);
        }
    }

    /* Write call edges */
    for (bore_call_edge_t *e = idx->call_edges; e; e = e->next) {
        fprintf(f, "C\t%s\t%s\t%s\t%d\n",
                e->caller->name, e->callee->name, e->file_path, e->line);
    }

    /* Write import edges */
    for (bore_import_edge_t *e = idx->import_edges; e; e = e->next) {
        fprintf(f, "I\t%s\t%s\t%d\n",
                e->importer_path, e->imported_name, e->line);
    }

    fclose(f);
    free(bore_dir);
    free(idx_path);

    return 0;
}

/* Find .bore directory by walking up from path, also checking cwd */
static char *find_bore_dir(const char *start_path)
{
    char *path = bore_strdup(start_path);

    /* If it's a file, start from its directory */
    if (!bore_is_directory(path)) {
        char *last_slash = strrchr(path, '/');
        if (last_slash) {
            *last_slash = '\0';
        } else {
            free(path);
            path = bore_strdup(".");
        }
    }

    /* Walk up looking for .bore directory */
    while (path[0]) {
        char *bore_dir = bore_join_path(path, ".bore");
        char *idx_path = bore_join_path(bore_dir, "symbols.idx");
        bool found = bore_file_exists(idx_path);
        free(idx_path);

        if (found) {
            free(path);
            return bore_dir;
        }
        free(bore_dir);

        /* Move up one directory */
        char *last_slash = strrchr(path, '/');
        if (last_slash && last_slash != path) {
            *last_slash = '\0';
        } else {
            break;
        }
    }

    free(path);

    /* Fallback: check current working directory */
    if (bore_file_exists(".bore/symbols.idx")) {
        return bore_strdup(".bore");
    }

    return NULL;
}

/* Load index from disk */
bore_symbol_index_t *bore_index_load(const char *base_path)
{
    /* Try direct path first */
    char *bore_dir = bore_join_path(base_path, ".bore");
    char *idx_path = bore_join_path(bore_dir, "symbols.idx");

    FILE *f = fopen(idx_path, "r");
    if (!f) {
        /* Try walking up to find .bore directory */
        free(bore_dir);
        free(idx_path);

        bore_dir = find_bore_dir(base_path);
        if (!bore_dir) {
            return NULL;
        }
        idx_path = bore_join_path(bore_dir, "symbols.idx");
        f = fopen(idx_path, "r");
        if (!f) {
            free(bore_dir);
            free(idx_path);
            return NULL;
        }
    }

    bore_symbol_index_t *idx = bore_index_new();

    char linebuf[BORE_MAX_LINE];

    /* Read and verify header */
    if (!fgets(linebuf, sizeof(linebuf), f) ||
        strncmp(linebuf, "BORE_INDEX_V1", 13) != 0) {
        fclose(f);
        bore_index_free(idx);
        free(bore_dir);
        free(idx_path);
        return NULL;
    }

    /* Skip count lines */
    for (int i = 0; i < 3 && fgets(linebuf, sizeof(linebuf), f); i++) {}

    /* Read symbols and edges */
    while (fgets(linebuf, sizeof(linebuf), f)) {
        size_t len = strlen(linebuf);
        if (len > 0 && linebuf[len-1] == '\n') linebuf[len-1] = '\0';

        if (linebuf[0] == 'S' && linebuf[1] == '\t') {
            /* Symbol: S\tname\tkind\tfile\tline */
            char *name = strtok(linebuf + 2, "\t");
            char *kind_str = strtok(NULL, "\t");
            char *file = strtok(NULL, "\t");
            char *line_str = strtok(NULL, "\t");

            if (name && kind_str && file && line_str) {
                bore_symbol_t *sym = symbol_new(name, (bore_sym_kind_t)atoi(kind_str),
                                                file, atoi(line_str));
                index_add_symbol(idx, sym);
            }
        } else if (linebuf[0] == 'I' && linebuf[1] == '\t') {
            /* Import: I\timporter\timported\tline */
            char *importer = strtok(linebuf + 2, "\t");
            char *imported = strtok(NULL, "\t");
            char *line_str = strtok(NULL, "\t");

            if (importer && imported && line_str) {
                index_add_import_edge(idx, importer, imported, atoi(line_str));
            }
        } else if (linebuf[0] == 'C' && linebuf[1] == '\t') {
            /* Call: C\tcaller_name\tcallee_name\tfile_path\tline */
            char *caller_name = strtok(linebuf + 2, "\t");
            char *callee_name = strtok(NULL, "\t");
            char *file = strtok(NULL, "\t");
            char *line_str = strtok(NULL, "\t");

            if (caller_name && callee_name && file && line_str) {
                bore_symbol_t *caller = find_symbol_by_name(idx, caller_name);
                bore_symbol_t *callee = find_symbol_by_name(idx, callee_name);
                /* Only add edge if both symbols exist */
                if (caller && callee) {
                    index_add_call_edge(idx, caller, callee, file, atoi(line_str));
                }
            }
        }
    }

    fclose(f);
    idx->index_path = idx_path;
    free(bore_dir);

    return idx;
}

bore_symbol_t **bore_index_find(bore_symbol_index_t *idx, const char *name, int *count)
{
    if (!idx || !name || !count) return NULL;

    /* Count matches first */
    int n = 0;
    unsigned int h = hash_name(name);
    for (bore_symbol_t *sym = idx->symbols[h]; sym; sym = sym->next) {
        if (strcmp(sym->name, name) == 0) n++;
    }

    if (n == 0) {
        *count = 0;
        return NULL;
    }

    bore_symbol_t **results = bore_calloc((size_t)n, sizeof(*results));
    int i = 0;
    for (bore_symbol_t *sym = idx->symbols[h]; sym; sym = sym->next) {
        if (strcmp(sym->name, name) == 0) {
            results[i++] = sym;
        }
    }

    *count = n;
    return results;
}

bore_call_edge_t **bore_index_callers(bore_symbol_index_t *idx,
                                       const char *func_name, int *count)
{
    if (!idx || !func_name || !count) return NULL;

    /* Count callers */
    int n = 0;
    for (bore_call_edge_t *e = idx->call_edges; e; e = e->next) {
        if (strcmp(e->callee->name, func_name) == 0) n++;
    }

    if (n == 0) {
        *count = 0;
        return NULL;
    }

    bore_call_edge_t **results = bore_calloc((size_t)n, sizeof(*results));
    int i = 0;
    for (bore_call_edge_t *e = idx->call_edges; e; e = e->next) {
        if (strcmp(e->callee->name, func_name) == 0) {
            results[i++] = e;
        }
    }

    *count = n;
    return results;
}

bore_call_edge_t **bore_index_calls(bore_symbol_index_t *idx,
                                     const char *func_name, int *count)
{
    if (!idx || !func_name || !count) return NULL;

    /* Count calls */
    int n = 0;
    for (bore_call_edge_t *e = idx->call_edges; e; e = e->next) {
        if (strcmp(e->caller->name, func_name) == 0) n++;
    }

    if (n == 0) {
        *count = 0;
        return NULL;
    }

    bore_call_edge_t **results = bore_calloc((size_t)n, sizeof(*results));
    int i = 0;
    for (bore_call_edge_t *e = idx->call_edges; e; e = e->next) {
        if (strcmp(e->caller->name, func_name) == 0) {
            results[i++] = e;
        }
    }

    *count = n;
    return results;
}

bore_import_edge_t **bore_index_imports(bore_symbol_index_t *idx,
                                         const char *file_path, int *count)
{
    if (!idx || !file_path || !count) return NULL;

    int n = 0;
    for (bore_import_edge_t *e = idx->import_edges; e; e = e->next) {
        if (strcmp(e->importer_path, file_path) == 0) n++;
    }

    if (n == 0) {
        *count = 0;
        return NULL;
    }

    bore_import_edge_t **results = bore_calloc((size_t)n, sizeof(*results));
    int i = 0;
    for (bore_import_edge_t *e = idx->import_edges; e; e = e->next) {
        if (strcmp(e->importer_path, file_path) == 0) {
            results[i++] = e;
        }
    }

    *count = n;
    return results;
}

bore_import_edge_t **bore_index_imported_by(bore_symbol_index_t *idx,
                                             const char *module_name, int *count)
{
    if (!idx || !module_name || !count) return NULL;

    int n = 0;
    for (bore_import_edge_t *e = idx->import_edges; e; e = e->next) {
        if (strstr(e->imported_name, module_name) != NULL) n++;
    }

    if (n == 0) {
        *count = 0;
        return NULL;
    }

    bore_import_edge_t **results = bore_calloc((size_t)n, sizeof(*results));
    int i = 0;
    for (bore_import_edge_t *e = idx->import_edges; e; e = e->next) {
        if (strstr(e->imported_name, module_name) != NULL) {
            results[i++] = e;
        }
    }

    *count = n;
    return results;
}

/* Helper: check if symbol is a container type (can have children) */
static bool is_container_kind(bore_sym_kind_t kind)
{
    return kind == BORE_SYM_CLASS || kind == BORE_SYM_STRUCT ||
           kind == BORE_SYM_INTERFACE || kind == BORE_SYM_MODULE;
}

/* Helper: compare symbols for sorting (by file, then line) */
static int sym_compare(const void *a, const void *b)
{
    const bore_symbol_t * const *pa = a;
    const bore_symbol_t * const *pb = b;
    const bore_symbol_t *sa = *pa;
    const bore_symbol_t *sb = *pb;

    /* First by file path */
    int cmp = strcmp(sa->file_path, sb->file_path);
    if (cmp != 0) return cmp;

    /* Then by line number */
    return sa->def_line - sb->def_line;
}

/* Helper: check if file matches any of the filter paths */
static bool file_matches_filter(const char *file_path, const char **filters, int filter_count)
{
    if (!filters || filter_count == 0) return true;  /* No filter = match all */

    for (int i = 0; i < filter_count; i++) {
        /* Match if file path ends with the filter or equals it */
        const char *filter = filters[i];
        size_t flen = strlen(filter);
        size_t plen = strlen(file_path);

        if (plen >= flen) {
            /* Check if file_path ends with filter */
            if (strcmp(file_path + plen - flen, filter) == 0) {
                return true;
            }
        }
        /* Also check if filter is contained in path */
        if (strstr(file_path, filter) != NULL) {
            return true;
        }
    }
    return false;
}

void bore_index_print_hierarchy_filtered(bore_symbol_index_t *idx, FILE *out,
                                          const char **filters, int filter_count)
{
    if (!idx || !out) return;

    /* Collect all symbols with definitions into an array */
    int cap = 256;
    int count = 0;
    bore_symbol_t **syms = bore_malloc((size_t)cap * sizeof(*syms));

    for (int i = 0; i < idx->symbol_cap; i++) {
        for (bore_symbol_t *sym = idx->symbols[i]; sym; sym = sym->next) {
            if (sym->def_line > 0 && sym->file_path && sym->file_path[0]) {
                /* Apply filter */
                if (!file_matches_filter(sym->file_path, filters, filter_count)) {
                    continue;
                }
                if (count >= cap) {
                    cap *= 2;
                    syms = bore_realloc(syms, (size_t)cap * sizeof(*syms));
                }
                syms[count++] = sym;
            }
        }
    }

    if (count == 0) {
        fprintf(out, "No symbols found.\n");
        free(syms);
        return;
    }

    /* Sort by file path, then line number */
    qsort(syms, (size_t)count, sizeof(*syms), sym_compare);

    /* Print grouped by file */
    const char *current_file = NULL;
    bore_symbol_t *current_container = NULL;

    for (int i = 0; i < count; i++) {
        bore_symbol_t *sym = syms[i];

        /* New file? */
        if (!current_file || strcmp(sym->file_path, current_file) != 0) {
            current_file = sym->file_path;
            current_container = NULL;
            fprintf(out, "\n%s\n", current_file);
        }

        /* Check if this is a container (class, struct, etc.) */
        if (is_container_kind(sym->kind)) {
            current_container = sym;
            fprintf(out, "  %s %s:%d\n",
                    sym->name,
                    bore_sym_kind_name(sym->kind),
                    sym->def_line);
        }
        /* Check if this is a method/function that belongs to a container */
        else if (sym->kind == BORE_SYM_METHOD ||
                 sym->kind == BORE_SYM_FUNCTION) {
            /* Heuristic: if we have a current container and this symbol
             * appears after it in the same file, it might belong to it.
             * For methods, indent under the container. */
            if (current_container && sym->kind == BORE_SYM_METHOD) {
                fprintf(out, "    %s():%d\n",
                        sym->name,
                        sym->def_line);
            } else {
                /* Standalone function */
                current_container = NULL;
                fprintf(out, "  %s():%d\n",
                        sym->name,
                        sym->def_line);
            }
        }
        /* Other symbol types */
        else {
            fprintf(out, "  %s %s:%d\n",
                    sym->name,
                    bore_sym_kind_name(sym->kind),
                    sym->def_line);
        }
    }

    fprintf(out, "\n");
    free(syms);
}

void bore_index_print_hierarchy(bore_symbol_index_t *idx, FILE *out)
{
    bore_index_print_hierarchy_filtered(idx, out, NULL, 0);
}

const char *bore_sym_kind_name(bore_sym_kind_t kind)
{
    static const char *names[] = {
        "unknown",
        "function",
        "method",
        "class",
        "struct",
        "interface",
        "variable",
        "constant",
        "type",
        "module"
    };

    if (kind < 0 || kind >= BORE_SYM_COUNT) {
        return "unknown";
    }
    return names[kind];
}
