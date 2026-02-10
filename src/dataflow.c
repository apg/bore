/*
 * dataflow.c - Intra-procedural data flow analysis
 *
 * Simple assignment-chain tracking using heuristics.
 * For more accurate analysis, use tree-sitter build.
 */

#include "bore.h"
#include "dataflow.h"
#include "patterns.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Source type names */
static const char *source_type_names[] = {
    "unknown",
    "literal",
    "parameter",
    "local",
    "global",
    "call_return",
    "field",
    "index",
    "external"
};

/* Known taint sources (functions that return external input) */
static const char *taint_sources[] = {
    /* Standard I/O */
    "scanf", "fscanf", "gets", "fgets", "getchar", "getc", "fgetc",
    "read", "fread", "getline", "getdelim",
    /* Network */
    "recv", "recvfrom", "recvmsg",
    /* Environment */
    "getenv", "getopt",
    /* User input (various languages) */
    "input",           /* Python */
    "readline",        /* Node.js, Ruby */
    "prompt",
    "request.body", "request.query", "request.params",  /* Web frameworks */
    "req.body", "req.query", "req.params",
    NULL
};

/* Known taint sinks (dangerous operations with untrusted data) */
static const char *taint_sinks[] = {
    /* SQL injection */
    "sqlite3_exec", "mysql_query", "PQexec",
    "execute", "executemany", "raw",
    /* Command injection */
    "system", "popen", "exec", "execl", "execle", "execlp",
    "execv", "execve", "execvp", "spawn",
    "eval", "subprocess",
    /* File operations */
    "fopen", "open", "remove", "unlink", "rename",
    /* Format string */
    "printf", "fprintf", "sprintf", "snprintf",
    NULL
};

/* Helper: check if string is in list */
static bool is_in_list(const char *str, const char **list)
{
    for (int i = 0; list[i]; i++) {
        if (strcmp(str, list[i]) == 0) return true;
    }
    return false;
}

/* Helper: skip whitespace */
static const char *skip_ws(const char *p)
{
    while (*p && (*p == ' ' || *p == '\t')) p++;
    return p;
}

/* Helper: check if identifier char */
static bool is_ident_char(int c)
{
    return isalnum(c) || c == '_';
}

/* Create flow location (unused but kept for future use) */
#if 0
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

static bore_flow_loc_t *loc_new(const char *file, int line, const char *var,
                                 bore_source_type_t type)
{
    bore_flow_loc_t *loc = bore_calloc(1, sizeof(*loc));
    loc->file_path = bore_strdup(file);
    loc->line = line;
    loc->var_name = var ? bore_strdup(var) : NULL;
    loc->source_type = type;
    return loc;
}
#endif

/* Free flow location */
static void loc_free(bore_flow_loc_t *loc)
{
    if (!loc) return;
    free(loc->file_path);
    free(loc->var_name);
}

/* Create flow chain node */
static bore_flow_chain_t *chain_new(const char *file, int line, const char *var,
                                     bore_source_type_t type)
{
    bore_flow_chain_t *chain = bore_calloc(1, sizeof(*chain));
    chain->loc.file_path = file ? bore_strdup(file) : NULL;
    chain->loc.line = line;
    chain->loc.var_name = var ? bore_strdup(var) : NULL;
    chain->loc.source_type = type;
    return chain;
}

/* Free flow chain */
static void chain_free(bore_flow_chain_t *chain)
{
    while (chain) {
        bore_flow_chain_t *next = chain->next;
        free(chain->loc.file_path);
        free(chain->loc.var_name);
        free(chain);
        chain = next;
    }
}

const char *bore_source_type_name(bore_source_type_t type)
{
    if (type < 0 || type >= BORE_SOURCE_COUNT) {
        return "unknown";
    }
    return source_type_names[type];
}

/*
 * Analyze a line for assignments to a variable.
 * Returns the right-hand side source type.
 */
static bore_source_type_t analyze_assignment(const char *line, const char *var,
                                              char **rhs_var, char **rhs_func)
{
    *rhs_var = NULL;
    *rhs_func = NULL;

    /* Find variable followed by = */
    const char *p = line;
    while (*p) {
        /* Skip strings */
        if (*p == '"' || *p == '\'') {
            char quote = *p++;
            while (*p && *p != quote) {
                if (*p == '\\' && *(p + 1)) p++;
                p++;
            }
            if (*p) p++;
            continue;
        }

        /* Look for identifier */
        if (is_ident_char((unsigned char)*p)) {
            const char *start = p;
            while (is_ident_char((unsigned char)*p)) p++;
            size_t len = (size_t)(p - start);

            /* Check if this is our variable */
            if (strlen(var) == len && strncmp(start, var, len) == 0) {
                /* Check for assignment */
                const char *q = skip_ws(p);
                if (*q == '=' && *(q + 1) != '=') {
                    /* Found assignment to our variable */
                    q = skip_ws(q + 1);

                    /* Determine RHS type */
                    if (*q == '"' || *q == '\'') {
                        return BORE_SOURCE_LITERAL;
                    }
                    if (isdigit((unsigned char)*q) || (*q == '-' && isdigit((unsigned char)*(q + 1)))) {
                        return BORE_SOURCE_LITERAL;
                    }
                    if (strncmp(q, "true", 4) == 0 || strncmp(q, "false", 5) == 0 ||
                        strncmp(q, "nil", 3) == 0 || strncmp(q, "null", 4) == 0 ||
                        strncmp(q, "None", 4) == 0) {
                        return BORE_SOURCE_LITERAL;
                    }

                    /* Check for function call */
                    if (is_ident_char((unsigned char)*q)) {
                        const char *func_start = q;
                        while (is_ident_char((unsigned char)*q)) q++;
                        const char *func_end = q;
                        q = skip_ws(q);
                        if (*q == '(') {
                            *rhs_func = bore_strndup(func_start, (size_t)(func_end - func_start));
                            if (is_in_list(*rhs_func, taint_sources)) {
                                return BORE_SOURCE_EXTERNAL;
                            }
                            return BORE_SOURCE_CALL_RETURN;
                        }
                        /* It's a variable */
                        *rhs_var = bore_strndup(func_start, (size_t)(func_end - func_start));
                        return BORE_SOURCE_LOCAL;
                    }

                    return BORE_SOURCE_UNKNOWN;
                }
            }
            continue;
        }

        p++;
    }

    return BORE_SOURCE_UNKNOWN;
}

/*
 * Find where a variable is assigned within a function.
 */
bore_flow_result_t *bore_flow_analyze_from(const char *file_path, int line,
                                            const char *var_name)
{
    if (!file_path || !var_name) return NULL;

    FILE *f = fopen(file_path, "r");
    if (!f) return NULL;

    bore_flow_result_t *result = bore_calloc(1, sizeof(*result));
    result->target_var = bore_strdup(var_name);

    char linebuf[BORE_MAX_LINE];
    int line_num = 0;

    /* Analyze lines before the target */
    while (fgets(linebuf, sizeof(linebuf), f)) {
        line_num++;

        /* Only analyze lines before the target */
        if (line_num >= line) break;

        /* Look for assignments to our variable */
        char *rhs_var = NULL;
        char *rhs_func = NULL;
        bore_source_type_t src = analyze_assignment(linebuf, var_name, &rhs_var, &rhs_func);

        if (src != BORE_SOURCE_UNKNOWN) {
            bore_flow_chain_t *chain = chain_new(file_path, line_num,
                                                  rhs_var ? rhs_var : rhs_func, src);
            chain->next = result->sources;
            result->sources = chain;
            result->source_count++;

            if (src == BORE_SOURCE_EXTERNAL) {
                result->tainted = true;
            }
        }

        free(rhs_var);
        free(rhs_func);
    }

    fclose(f);
    return result;
}

/*
 * Find where a variable's value is used.
 */
bore_flow_result_t *bore_flow_analyze_to(const char *file_path, int line,
                                          const char *var_name)
{
    if (!file_path || !var_name) return NULL;

    FILE *f = fopen(file_path, "r");
    if (!f) return NULL;

    bore_flow_result_t *result = bore_calloc(1, sizeof(*result));
    result->target_var = bore_strdup(var_name);

    char linebuf[BORE_MAX_LINE];
    int line_num = 0;

    while (fgets(linebuf, sizeof(linebuf), f)) {
        line_num++;

        /* Only look at lines after the target */
        if (line_num <= line) continue;

        /* Check if variable is used in this line */
        const char *p = linebuf;
        while (*p) {
            /* Skip strings */
            if (*p == '"' || *p == '\'') {
                char quote = *p++;
                while (*p && *p != quote) {
                    if (*p == '\\' && *(p + 1)) p++;
                    p++;
                }
                if (*p) p++;
                continue;
            }

            /* Look for identifier */
            if (is_ident_char((unsigned char)*p)) {
                const char *start = p;
                while (is_ident_char((unsigned char)*p)) p++;
                size_t len = (size_t)(p - start);

                if (strlen(var_name) == len && strncmp(start, var_name, len) == 0) {
                    /* Found usage */
                    const char *q = skip_ws(p);

                    /* Determine usage type */
                    bore_source_type_t usage_type = BORE_SOURCE_LOCAL;

                    /* Check if it's an argument to a function */
                    if (*q == ')' || *q == ',') {
                        /* Likely a function argument - check for dangerous functions */
                        /* Look backwards for function name */
                        const char *r = start - 1;
                        while (r > linebuf && (*r == ' ' || *r == '\t' || *r == '(')) r--;
                        if (r > linebuf) {
                            const char *func_end = r + 1;
                            while (r > linebuf && is_ident_char((unsigned char)*r)) r--;
                            if (!is_ident_char((unsigned char)*r)) r++;
                            char *func_name = bore_strndup(r, (size_t)(func_end - r));
                            if (is_in_list(func_name, taint_sinks)) {
                                usage_type = BORE_SOURCE_EXTERNAL;  /* Dangerous sink */
                            }
                            free(func_name);
                        }
                    }

                    bore_flow_chain_t *chain = chain_new(file_path, line_num, NULL, usage_type);
                    chain->next = result->sources;
                    result->sources = chain;
                    result->source_count++;
                    break;  /* Only count once per line */
                }
                continue;
            }

            p++;
        }
    }

    fclose(f);
    return result;
}

/*
 * Simple taint analysis - find paths from taint sources to sinks.
 */
bore_taint_path_t *bore_flow_find_taint(const char *path)
{
    /* This is a simplified implementation that looks for patterns */
    if (!path) return NULL;

    bore_taint_path_t *paths = NULL;

    /* For now, just scan the file for taint source/sink pairs */
    FILE *f = fopen(path, "r");
    if (!f) return NULL;

    /* Track tainted variables */
    char *tainted_vars[64];
    int tainted_count = 0;

    char linebuf[BORE_MAX_LINE];
    int line_num = 0;

    while (fgets(linebuf, sizeof(linebuf), f) && tainted_count < 64) {
        line_num++;

        /* Look for taint sources */
        for (int i = 0; taint_sources[i]; i++) {
            const char *pos = strstr(linebuf, taint_sources[i]);
            if (pos && pos > linebuf) {
                /* Check if it's a function call */
                const char *after = pos + strlen(taint_sources[i]);
                after = skip_ws(after);
                if (*after == '(') {
                    /* Look for variable being assigned */
                    const char *p = linebuf;
                    while (p < pos) {
                        if (is_ident_char((unsigned char)*p)) {
                            const char *start = p;
                            while (is_ident_char((unsigned char)*p)) p++;
                            p = skip_ws(p);
                            if (*p == '=' && *(p + 1) != '=') {
                                /* Found assignment - this variable is now tainted */
                                char *var = bore_strndup(start, (size_t)(p - start - 1));
                                /* Trim whitespace */
                                size_t len = strlen(var);
                                while (len > 0 && (var[len-1] == ' ' || var[len-1] == '\t')) {
                                    var[--len] = '\0';
                                }
                                if (len > 0) {
                                    tainted_vars[tainted_count++] = var;
                                } else {
                                    free(var);
                                }
                                break;
                            }
                        }
                        p++;
                    }
                }
            }
        }

        /* Look for taint sinks with tainted variables */
        for (int i = 0; taint_sinks[i]; i++) {
            const char *pos = strstr(linebuf, taint_sinks[i]);
            if (pos) {
                /* Check if any tainted variable is used here */
                for (int j = 0; j < tainted_count; j++) {
                    if (strstr(linebuf, tainted_vars[j])) {
                        /* Found potential taint path */
                        bore_taint_path_t *tp = bore_calloc(1, sizeof(*tp));
                        tp->source_desc = bore_strdup("external input");
                        tp->sink_desc = bore_strdup(taint_sinks[i]);
                        tp->source_loc.file_path = bore_strdup(path);
                        tp->source_loc.var_name = bore_strdup(tainted_vars[j]);
                        tp->sink_loc.file_path = bore_strdup(path);
                        tp->sink_loc.line = line_num;
                        tp->next = paths;
                        paths = tp;
                    }
                }
            }
        }
    }

    /* Cleanup */
    for (int i = 0; i < tainted_count; i++) {
        free(tainted_vars[i]);
    }

    fclose(f);
    return paths;
}

void bore_flow_free_result(bore_flow_result_t *result)
{
    if (!result) return;
    free(result->target_var);
    chain_free(result->sources);
    free(result);
}

void bore_flow_free_taint(bore_taint_path_t *paths)
{
    while (paths) {
        bore_taint_path_t *next = paths->next;
        free(paths->source_desc);
        free(paths->sink_desc);
        loc_free(&paths->source_loc);
        loc_free(&paths->sink_loc);
        chain_free(paths->path);
        free(paths);
        paths = next;
    }
}

void bore_flow_print_result(bore_flow_result_t *result, FILE *out)
{
    if (!result || !out) return;

    fprintf(out, "Data flow for '%s':\n", result->target_var);
    if (result->tainted) {
        fprintf(out, "  WARNING: Variable may contain external input!\n");
    }

    fprintf(out, "  Sources (%d):\n", result->source_count);
    for (bore_flow_chain_t *c = result->sources; c; c = c->next) {
        fprintf(out, "    %s:%d - %s",
                c->loc.file_path, c->loc.line,
                bore_source_type_name(c->loc.source_type));
        if (c->loc.var_name) {
            fprintf(out, " (%s)", c->loc.var_name);
        }
        fprintf(out, "\n");
    }
}

void bore_flow_print_taint(bore_taint_path_t *paths, FILE *out)
{
    if (!out) return;

    if (!paths) {
        fprintf(out, "No taint paths found.\n");
        return;
    }

    fprintf(out, "Potential taint paths:\n");
    int count = 0;
    for (bore_taint_path_t *p = paths; p; p = p->next) {
        count++;
        fprintf(out, "\n  [%d] %s -> %s\n", count, p->source_desc, p->sink_desc);
        fprintf(out, "      Variable: %s\n", p->source_loc.var_name);
        fprintf(out, "      Sink: %s:%d\n", p->sink_loc.file_path, p->sink_loc.line);
    }
}
