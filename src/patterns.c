/*
 * patterns.c - Language-specific definition/reference patterns for bore
 *
 * Supports detection of function/class/variable definitions vs references
 * using language-specific pattern matching.
 */

#include "bore.h"
#include "patterns.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Extension to language mapping */
static const struct {
    const char *ext;
    bore_lang_t lang;
} ext_map[] = {
    /* C/C++ */
    {".c", BORE_LANG_C},
    {".h", BORE_LANG_C},
    {".cc", BORE_LANG_CPP},
    {".cpp", BORE_LANG_CPP},
    {".cxx", BORE_LANG_CPP},
    {".hpp", BORE_LANG_CPP},
    {".hxx", BORE_LANG_CPP},
    {".hh", BORE_LANG_CPP},

    /* Go */
    {".go", BORE_LANG_GO},

    /* Python */
    {".py", BORE_LANG_PYTHON},
    {".pyi", BORE_LANG_PYTHON},

    /* JavaScript/TypeScript */
    {".js", BORE_LANG_JAVASCRIPT},
    {".jsx", BORE_LANG_JAVASCRIPT},
    {".mjs", BORE_LANG_JAVASCRIPT},
    {".cjs", BORE_LANG_JAVASCRIPT},
    {".ts", BORE_LANG_TYPESCRIPT},
    {".tsx", BORE_LANG_TYPESCRIPT},

    /* Rust */
    {".rs", BORE_LANG_RUST},

    /* Java */
    {".java", BORE_LANG_JAVA},

    /* Ruby */
    {".rb", BORE_LANG_RUBY},

    /* PHP */
    {".php", BORE_LANG_PHP},

    /* Swift */
    {".swift", BORE_LANG_SWIFT},

    /* Kotlin */
    {".kt", BORE_LANG_KOTLIN},
    {".kts", BORE_LANG_KOTLIN},

    /* Scala */
    {".scala", BORE_LANG_SCALA},

    /* Lua */
    {".lua", BORE_LANG_LUA},

    /* Shell */
    {".sh", BORE_LANG_SHELL},
    {".bash", BORE_LANG_SHELL},
    {".zsh", BORE_LANG_SHELL},

    /* OCaml */
    {".ml", BORE_LANG_OCAML},
    {".mli", BORE_LANG_OCAML},

    /* C# */
    {".cs", BORE_LANG_CSHARP},

    /* Elixir */
    {".ex", BORE_LANG_ELIXIR},
    {".exs", BORE_LANG_ELIXIR},

    /* Haskell */
    {".hs", BORE_LANG_HASKELL},
    {".lhs", BORE_LANG_HASKELL},

    /* Zig */
    {".zig", BORE_LANG_ZIG},

    {NULL, BORE_LANG_UNKNOWN}
};

/* Language names */
static const char *lang_names[] = {
    "unknown",
    "c",
    "c++",
    "go",
    "python",
    "javascript",
    "typescript",
    "rust",
    "java",
    "ruby",
    "php",
    "swift",
    "kotlin",
    "scala",
    "lua",
    "shell",
    "ocaml",
    "c#",
    "elixir",
    "haskell",
    "zig"
};

bore_lang_t bore_detect_language(const char *path)
{
    if (!path) return BORE_LANG_UNKNOWN;

    const char *dot = strrchr(path, '.');
    if (!dot) return BORE_LANG_UNKNOWN;

    for (int i = 0; ext_map[i].ext; i++) {
        if (strcmp(dot, ext_map[i].ext) == 0) {
            return ext_map[i].lang;
        }
    }

    return BORE_LANG_UNKNOWN;
}

const char *bore_lang_name(bore_lang_t lang)
{
    if (lang < 0 || lang >= BORE_LANG_COUNT) {
        return "unknown";
    }
    return lang_names[lang];
}

/* Helper: check if character is valid identifier char */
static bool is_ident_char(int c)
{
    return isalnum(c) || c == '_';
}

/* Helper: find identifier in line, return pointer to start or NULL */
static const char *find_identifier(const char *line, const char *ident, bool ignore_case)
{
    size_t ident_len = strlen(ident);
    const char *p = line;

    while (*p) {
        const char *found;
        if (ignore_case) {
            /* Case-insensitive search */
            found = p;
            while (*found) {
                if (tolower((unsigned char)*found) == tolower((unsigned char)ident[0])) {
                    bool match = true;
                    for (size_t i = 0; i < ident_len && match; i++) {
                        if (tolower((unsigned char)found[i]) != tolower((unsigned char)ident[i])) {
                            match = false;
                        }
                    }
                    if (match) break;
                }
                found++;
            }
            if (!*found) return NULL;
        } else {
            found = strstr(p, ident);
        }

        if (!found) return NULL;

        /* Check word boundaries */
        bool start_ok = (found == line) || !is_ident_char((unsigned char)*(found - 1));
        bool end_ok = !is_ident_char((unsigned char)*(found + ident_len));

        if (start_ok && end_ok) {
            return found;
        }

        p = found + 1;
    }

    return NULL;
}

/* Helper: skip whitespace */
static const char *skip_ws(const char *p)
{
    while (*p && (*p == ' ' || *p == '\t')) p++;
    return p;
}

/* Helper: check if line starts with keyword (after whitespace) */
static bool starts_with_keyword(const char *line, const char *keyword)
{
    line = skip_ws(line);
    size_t len = strlen(keyword);
    return strncmp(line, keyword, len) == 0 && !is_ident_char((unsigned char)line[len]);
}

/* Helper: check pattern "keyword NAME(" for function definitions */
static bool is_func_def_pattern(const char *line, const char *ident,
                                 const char *keyword, bool ignore_case)
{
    const char *p = skip_ws(line);

    /* Look for keyword */
    size_t kw_len = strlen(keyword);
    if (strncmp(p, keyword, kw_len) != 0) return false;
    if (is_ident_char((unsigned char)p[kw_len])) return false;

    p = skip_ws(p + kw_len);

    /* Check for identifier */
    const char *id_start = find_identifier(p, ident, ignore_case);
    if (!id_start) return false;

    /* Must be right after keyword (allowing whitespace) */
    if (id_start != p) return false;

    /* Check for '(' after identifier */
    p = id_start + strlen(ident);
    p = skip_ws(p);
    return *p == '(';
}

/* Helper: check for class/struct definition */
static bool is_class_def_pattern(const char *line, const char *ident,
                                  const char *keyword, bool ignore_case)
{
    const char *p = skip_ws(line);

    /* Look for keyword */
    size_t kw_len = strlen(keyword);
    if (strncmp(p, keyword, kw_len) != 0) return false;
    if (is_ident_char((unsigned char)p[kw_len])) return false;

    p = skip_ws(p + kw_len);

    /* Check for identifier */
    const char *id_start = find_identifier(p, ident, ignore_case);
    if (!id_start) return false;

    /* Must be right after keyword */
    if (id_start != p) return false;

    /* After identifier should be : or { or ( or whitespace/newline */
    p = id_start + strlen(ident);
    p = skip_ws(p);
    return *p == ':' || *p == '{' || *p == '(' || *p == '\0' || *p == '\n';
}

/* Helper: check for variable assignment "NAME =" or "NAME :=" */
static bool is_var_def_pattern(const char *line, const char *ident, bool ignore_case)
{
    const char *id_pos = find_identifier(line, ident, ignore_case);
    if (!id_pos) return false;

    const char *p = id_pos + strlen(ident);
    p = skip_ws(p);

    /* Check for = or := */
    if (*p == '=') return true;
    if (*p == ':' && *(p + 1) == '=') return true;

    return false;
}

/* C/C++ definition detection */
static bore_match_type_t check_c_definition(const char *line, const char *ident, bool ignore_case)
{
    /* Skip comments and preprocessor */
    const char *trimmed = skip_ws(line);
    if (*trimmed == '#' || strncmp(trimmed, "//", 2) == 0 || strncmp(trimmed, "/*", 2) == 0) {
        return BORE_MATCH_NONE;
    }

    /* Check for struct/union/enum/class definitions */
    if (is_class_def_pattern(line, ident, "struct", ignore_case) ||
        is_class_def_pattern(line, ident, "union", ignore_case) ||
        is_class_def_pattern(line, ident, "enum", ignore_case) ||
        is_class_def_pattern(line, ident, "class", ignore_case) ||
        is_class_def_pattern(line, ident, "typedef", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* Check for function definition pattern: "type NAME(" at start of line */
    const char *id_pos = find_identifier(line, ident, ignore_case);
    if (id_pos) {
        const char *after_id = id_pos + strlen(ident);
        after_id = skip_ws(after_id);

        /* Function definition: NAME followed by ( */
        if (*after_id == '(') {
            /* Make sure it's not just a call - should be at reasonable indent */
            int leading_space = (int)(skip_ws(line) - line);
            int id_offset = (int)(id_pos - line);

            /* Definition typically has identifier early in line */
            if (id_offset - leading_space < 40) {
                /* Check if line contains type keywords before identifier */
                const char *before_id = line;
                while (before_id < id_pos) {
                    if (strncmp(before_id, "void", 4) == 0 ||
                        strncmp(before_id, "int", 3) == 0 ||
                        strncmp(before_id, "char", 4) == 0 ||
                        strncmp(before_id, "bool", 4) == 0 ||
                        strncmp(before_id, "static", 6) == 0 ||
                        strncmp(before_id, "const", 5) == 0 ||
                        *before_id == '*') {
                        return BORE_MATCH_DEFINITION;
                    }
                    before_id++;
                }
                /* No clear type, could be definition or call */
            }
        }
    }

    /* If identifier found, it's at least a reference */
    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* Go method definition: func (receiver) NAME( */
static bool is_go_method_def(const char *line, const char *ident, bool ignore_case)
{
    const char *p = skip_ws(line);

    /* Must start with "func" */
    if (strncmp(p, "func", 4) != 0 || is_ident_char((unsigned char)p[4])) {
        return false;
    }
    p = skip_ws(p + 4);

    /* Check for receiver: (receiver Type) */
    if (*p != '(') {
        return false;  /* No receiver - regular function, not method */
    }

    /* Skip the receiver part */
    int paren_depth = 1;
    p++;
    while (*p && paren_depth > 0) {
        if (*p == '(') paren_depth++;
        else if (*p == ')') paren_depth--;
        p++;
    }

    if (paren_depth != 0) return false;

    /* Now we should be at the method name */
    p = skip_ws(p);

    /* Check for our identifier */
    const char *id_start = find_identifier(p, ident, ignore_case);
    if (!id_start || id_start != p) return false;

    /* Must be followed by ( */
    p = id_start + strlen(ident);
    p = skip_ws(p);
    return *p == '(';
}

/* Go definition detection */
static bore_match_type_t check_go_definition(const char *line, const char *ident, bool ignore_case)
{
    /* func NAME( - regular function */
    if (is_func_def_pattern(line, ident, "func", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* func (receiver) NAME( - method */
    if (is_go_method_def(line, ident, ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* type NAME struct/interface */
    if (starts_with_keyword(line, "type")) {
        const char *p = skip_ws(line);
        p = skip_ws(p + 4);  /* Skip "type" */
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* var NAME or const NAME */
    if (starts_with_keyword(line, "var") || starts_with_keyword(line, "const")) {
        const char *p = skip_ws(line);
        p = skip_ws(p + (line[0] == 'v' ? 3 : 5));
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* NAME := (short variable declaration) */
    if (is_var_def_pattern(line, ident, ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* Python definition detection */
static bore_match_type_t check_python_definition(const char *line, const char *ident, bool ignore_case)
{
    /* def NAME( */
    if (is_func_def_pattern(line, ident, "def", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* class NAME */
    if (is_class_def_pattern(line, ident, "class", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* NAME = (at start of line with minimal indent, likely module-level) */
    const char *trimmed = skip_ws(line);
    if (find_identifier(trimmed, ident, ignore_case) == trimmed) {
        const char *after = trimmed + strlen(ident);
        after = skip_ws(after);
        if (*after == '=' && *(after + 1) != '=') {
            return BORE_MATCH_DEFINITION;
        }
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* JavaScript/TypeScript definition detection */
static bore_match_type_t check_js_definition(const char *line, const char *ident, bool ignore_case)
{
    /* function NAME( */
    if (is_func_def_pattern(line, ident, "function", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* class NAME */
    if (is_class_def_pattern(line, ident, "class", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* const/let/var NAME */
    if (starts_with_keyword(line, "const") ||
        starts_with_keyword(line, "let") ||
        starts_with_keyword(line, "var")) {
        const char *p = skip_ws(line);
        /* Skip keyword */
        while (*p && is_ident_char((unsigned char)*p)) p++;
        p = skip_ws(p);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* export function/class/const */
    if (starts_with_keyword(line, "export")) {
        const char *p = skip_ws(line);
        p = skip_ws(p + 6);  /* Skip "export" */
        if (strncmp(p, "default", 7) == 0) {
            p = skip_ws(p + 7);
        }
        /* Now check what follows */
        if (is_func_def_pattern(p, ident, "function", ignore_case) ||
            is_class_def_pattern(p, ident, "class", ignore_case)) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* async function NAME( */
    if (starts_with_keyword(line, "async")) {
        const char *p = skip_ws(line);
        p = skip_ws(p + 5);  /* Skip "async" */
        if (is_func_def_pattern(p, ident, "function", ignore_case)) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* Arrow function: NAME = (...) => or NAME = async (...) => */
    const char *id_pos = find_identifier(line, ident, ignore_case);
    if (id_pos) {
        const char *p = id_pos + strlen(ident);
        p = skip_ws(p);
        if (*p == '=' || (*p == ':' && *(p+1) != ':')) {
            p = skip_ws(p + 1);
            /* Check for arrow function patterns */
            if (*p == '(' || strncmp(p, "async", 5) == 0 ||
                strncmp(p, "function", 8) == 0) {
                return BORE_MATCH_DEFINITION;
            }
        }
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* Rust definition detection */
static bore_match_type_t check_rust_definition(const char *line, const char *ident, bool ignore_case)
{
    /* fn NAME( */
    if (is_func_def_pattern(line, ident, "fn", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* pub fn NAME( */
    if (starts_with_keyword(line, "pub")) {
        const char *p = skip_ws(line);
        p = skip_ws(p + 3);
        if (is_func_def_pattern(p, ident, "fn", ignore_case)) {
            return BORE_MATCH_DEFINITION;
        }
        /* pub struct/enum/trait */
        if (is_class_def_pattern(p, ident, "struct", ignore_case) ||
            is_class_def_pattern(p, ident, "enum", ignore_case) ||
            is_class_def_pattern(p, ident, "trait", ignore_case) ||
            is_class_def_pattern(p, ident, "type", ignore_case)) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* struct/enum/trait/impl NAME */
    if (is_class_def_pattern(line, ident, "struct", ignore_case) ||
        is_class_def_pattern(line, ident, "enum", ignore_case) ||
        is_class_def_pattern(line, ident, "trait", ignore_case) ||
        is_class_def_pattern(line, ident, "impl", ignore_case) ||
        is_class_def_pattern(line, ident, "type", ignore_case) ||
        is_class_def_pattern(line, ident, "mod", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* let NAME or let mut NAME */
    if (starts_with_keyword(line, "let")) {
        const char *p = skip_ws(line);
        p = skip_ws(p + 3);
        if (strncmp(p, "mut", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
            p = skip_ws(p + 3);
        }
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* const/static NAME */
    if (starts_with_keyword(line, "const") || starts_with_keyword(line, "static")) {
        const char *p = skip_ws(line);
        while (*p && is_ident_char((unsigned char)*p)) p++;
        p = skip_ws(p);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* Java definition detection */
static bore_match_type_t check_java_definition(const char *line, const char *ident, bool ignore_case)
{
    /* class/interface/enum NAME */
    if (is_class_def_pattern(line, ident, "class", ignore_case) ||
        is_class_def_pattern(line, ident, "interface", ignore_case) ||
        is_class_def_pattern(line, ident, "enum", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* public/private/protected class/interface */
    if (starts_with_keyword(line, "public") ||
        starts_with_keyword(line, "private") ||
        starts_with_keyword(line, "protected")) {
        const char *p = skip_ws(line);
        while (*p && is_ident_char((unsigned char)*p)) p++;
        p = skip_ws(p);
        /* Skip additional modifiers */
        while (strncmp(p, "static", 6) == 0 ||
               strncmp(p, "final", 5) == 0 ||
               strncmp(p, "abstract", 8) == 0) {
            while (*p && is_ident_char((unsigned char)*p)) p++;
            p = skip_ws(p);
        }
        if (is_class_def_pattern(p, ident, "class", ignore_case) ||
            is_class_def_pattern(p, ident, "interface", ignore_case) ||
            is_class_def_pattern(p, ident, "enum", ignore_case)) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* Method definition: modifiers type NAME( */
    const char *id_pos = find_identifier(line, ident, ignore_case);
    if (id_pos) {
        const char *after = id_pos + strlen(ident);
        after = skip_ws(after);
        if (*after == '(') {
            /* Check if there's a type before the identifier */
            const char *before = id_pos - 1;
            while (before > line && (*before == ' ' || *before == '\t')) before--;
            if (before > line && is_ident_char((unsigned char)*before)) {
                return BORE_MATCH_DEFINITION;
            }
        }
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* Ruby definition detection */
static bore_match_type_t check_ruby_definition(const char *line, const char *ident, bool ignore_case)
{
    /* def NAME */
    if (is_func_def_pattern(line, ident, "def", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* class NAME or module NAME */
    if (is_class_def_pattern(line, ident, "class", ignore_case) ||
        is_class_def_pattern(line, ident, "module", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* Shell definition detection */
static bore_match_type_t check_shell_definition(const char *line, const char *ident, bool ignore_case)
{
    /* NAME() { or function NAME */
    const char *id_pos = find_identifier(line, ident, ignore_case);
    if (id_pos) {
        const char *after = id_pos + strlen(ident);
        after = skip_ws(after);
        /* NAME() */
        if (*after == '(' && *(after + 1) == ')') {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* function NAME */
    if (is_func_def_pattern(line, ident, "function", ignore_case)) {
        return BORE_MATCH_DEFINITION;
    }

    /* NAME= (variable assignment) */
    if (id_pos) {
        const char *after = id_pos + strlen(ident);
        if (*after == '=') {
            return BORE_MATCH_DEFINITION;
        }
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

/* OCaml/SML definition detection */
static bore_match_type_t check_ml_definition(const char *line, const char *ident, bool ignore_case)
{
    const char *p = skip_ws(line);

    /* Skip comments */
    if (strncmp(p, "(*", 2) == 0) {
        return BORE_MATCH_NONE;
    }

    /* let NAME or let rec NAME (OCaml) */
    if (starts_with_keyword(line, "let")) {
        p = skip_ws(p + 3);
        /* Handle "let rec" */
        if (strncmp(p, "rec", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
            p = skip_ws(p + 3);
        }
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* val NAME (SML) */
    if (starts_with_keyword(line, "val")) {
        p = skip_ws(p + 3);
        /* Handle "val rec" (SML recursive) */
        if (strncmp(p, "rec", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
            p = skip_ws(p + 3);
        }
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* fun NAME (SML function) */
    if (starts_with_keyword(line, "fun")) {
        p = skip_ws(p + 3);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* type NAME or datatype NAME */
    if (starts_with_keyword(line, "type")) {
        p = skip_ws(p + 4);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }
    if (starts_with_keyword(line, "datatype")) {
        p = skip_ws(p + 8);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* module NAME (OCaml) */
    if (starts_with_keyword(line, "module")) {
        p = skip_ws(p + 6);
        /* Handle "module type" */
        if (strncmp(p, "type", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
            p = skip_ws(p + 4);
        }
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* structure NAME (SML) */
    if (starts_with_keyword(line, "structure")) {
        p = skip_ws(p + 9);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* signature NAME (SML) */
    if (starts_with_keyword(line, "signature")) {
        p = skip_ws(p + 9);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* functor NAME (SML) */
    if (starts_with_keyword(line, "functor")) {
        p = skip_ws(p + 7);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* exception NAME */
    if (starts_with_keyword(line, "exception")) {
        p = skip_ws(p + 9);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* external NAME (OCaml FFI) */
    if (starts_with_keyword(line, "external")) {
        p = skip_ws(p + 8);
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* class NAME (OCaml) */
    if (starts_with_keyword(line, "class")) {
        p = skip_ws(p + 5);
        /* Skip "type" for "class type" */
        if (strncmp(p, "type", 4) == 0 && !is_ident_char((unsigned char)p[4])) {
            p = skip_ws(p + 4);
        }
        /* Skip "virtual" for "class virtual" */
        if (strncmp(p, "virtual", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
            p = skip_ws(p + 7);
        }
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    /* method NAME (OCaml) */
    if (starts_with_keyword(line, "method")) {
        p = skip_ws(p + 6);
        /* Skip "private" or "virtual" */
        if (strncmp(p, "private", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
            p = skip_ws(p + 7);
        }
        if (strncmp(p, "virtual", 7) == 0 && !is_ident_char((unsigned char)p[7])) {
            p = skip_ws(p + 7);
        }
        if (find_identifier(p, ident, ignore_case) == p) {
            return BORE_MATCH_DEFINITION;
        }
    }

    if (find_identifier(line, ident, ignore_case)) {
        return BORE_MATCH_REFERENCE;
    }

    return BORE_MATCH_NONE;
}

bore_match_type_t bore_check_definition(const char *line, const char *identifier,
                                         bore_lang_t lang, bool ignore_case)
{
    if (!line || !identifier || !*identifier) {
        return BORE_MATCH_NONE;
    }

    switch (lang) {
    case BORE_LANG_C:
    case BORE_LANG_CPP:
        return check_c_definition(line, identifier, ignore_case);

    case BORE_LANG_GO:
        return check_go_definition(line, identifier, ignore_case);

    case BORE_LANG_PYTHON:
        return check_python_definition(line, identifier, ignore_case);

    case BORE_LANG_JAVASCRIPT:
    case BORE_LANG_TYPESCRIPT:
        return check_js_definition(line, identifier, ignore_case);

    case BORE_LANG_RUST:
        return check_rust_definition(line, identifier, ignore_case);

    case BORE_LANG_JAVA:
    case BORE_LANG_KOTLIN:
    case BORE_LANG_SCALA:
        return check_java_definition(line, identifier, ignore_case);

    case BORE_LANG_RUBY:
        return check_ruby_definition(line, identifier, ignore_case);

    case BORE_LANG_SHELL:
        return check_shell_definition(line, identifier, ignore_case);

    case BORE_LANG_OCAML:
        return check_ml_definition(line, identifier, ignore_case);

    case BORE_LANG_UNKNOWN:
    case BORE_LANG_PHP:
    case BORE_LANG_SWIFT:
    case BORE_LANG_LUA:
    case BORE_LANG_CSHARP:
    case BORE_LANG_ELIXIR:
    case BORE_LANG_HASKELL:
    case BORE_LANG_ZIG:
    case BORE_LANG_COUNT:
    default:
        /* Fallback: simple heuristics */
        if (find_identifier(line, identifier, ignore_case)) {
            /* Check for common definition patterns */
            if (is_func_def_pattern(line, identifier, "function", ignore_case) ||
                is_func_def_pattern(line, identifier, "def", ignore_case) ||
                is_func_def_pattern(line, identifier, "func", ignore_case) ||
                is_func_def_pattern(line, identifier, "fn", ignore_case) ||
                is_class_def_pattern(line, identifier, "class", ignore_case) ||
                is_class_def_pattern(line, identifier, "struct", ignore_case)) {
                return BORE_MATCH_DEFINITION;
            }
            return BORE_MATCH_REFERENCE;
        }
        return BORE_MATCH_NONE;
    }
}

/*
 * Try to extract a function/method name from a C-style definition line.
 * Looks for pattern: [modifiers] [return_type] NAME(
 */
static char *extract_c_style_scope(const char *line)
{
    const char *p = skip_ws(line);

    /* Skip common modifiers and return types */
    const char *modifiers[] = {
        "static", "inline", "extern", "const", "volatile",
        "public", "private", "protected", "virtual", "override",
        "async", "await", "final", "abstract",
        NULL
    };

    /* Skip modifiers */
    bool found_modifier;
    do {
        found_modifier = false;
        for (int i = 0; modifiers[i]; i++) {
            size_t len = strlen(modifiers[i]);
            if (strncmp(p, modifiers[i], len) == 0 && !is_ident_char((unsigned char)p[len])) {
                p = skip_ws(p + len);
                found_modifier = true;
                break;
            }
        }
    } while (found_modifier);

    /* Skip pointer markers and type qualifiers */
    while (*p == '*' || *p == '&') {
        p = skip_ws(p + 1);
    }

    /* Now we should be at either the return type or function name */
    /* Look for identifier followed by '(' - that's our function name */
    const char *last_ident_start = NULL;
    const char *last_ident_end = NULL;

    while (*p && *p != '{' && *p != ';') {
        /* Skip whitespace */
        while (*p && (*p == ' ' || *p == '\t')) p++;
        if (!*p || *p == '{' || *p == ';') break;

        /* If we find '(', the last identifier before it is the function name */
        if (*p == '(') {
            if (last_ident_start && last_ident_end) {
                return bore_strndup(last_ident_start, (size_t)(last_ident_end - last_ident_start));
            }
            return NULL;
        }

        /* Skip pointer markers */
        if (*p == '*' || *p == '&') {
            p++;
            continue;
        }

        /* Capture identifier */
        if (is_ident_char((unsigned char)*p)) {
            last_ident_start = p;
            while (is_ident_char((unsigned char)*p)) p++;
            last_ident_end = p;
            continue;
        }

        /* Skip other characters */
        p++;
    }

    return NULL;
}

/*
 * Extract scope by scanning backwards for function/class definitions.
 */
char *bore_extract_scope(char * const *lines, int line_count, int match_line,
                         bore_lang_t lang)
{
    if (!lines || match_line <= 0 || match_line > line_count) {
        return NULL;
    }

    /* Track brace depth to find enclosing scope */
    int brace_depth = 0;

    /* First pass: count braces from match line */
    for (int i = match_line; i >= 1; i--) {
        const char *line = lines[i];
        if (!line) continue;

        /* Count braces in this line (backwards) */
        for (int j = (int)strlen(line) - 1; j >= 0; j--) {
            char c = line[j];
            if (c == '}') brace_depth++;
            else if (c == '{') brace_depth--;
        }

        /* When brace_depth goes negative, we've found our enclosing scope */
        if (brace_depth < 0) {
            /* Look for function/class definition on this or previous lines */
            for (int k = i; k >= 1 && k > i - 5; k--) {
                const char *def_line = lines[k];
                if (!def_line) continue;

                /* Try to extract the scope name */
                const char *p = skip_ws(def_line);

                /* Check for various definition keywords */
                const char *keywords[] = {
                    "func", "function", "def", "fn", "pub fn",
                    "class", "struct", "interface", "impl", "trait",
                    "module", "namespace", "type", "enum",
                    /* ML family */
                    "let", "let rec", "fun", "val",
                    "structure", "signature", "functor",
                    NULL
                };

                for (int kw = 0; keywords[kw]; kw++) {
                    const char *keyword = keywords[kw];
                    size_t kw_len = strlen(keyword);

                    /* Handle "pub fn" specially */
                    if (strcmp(keyword, "pub fn") == 0) {
                        if (strncmp(p, "pub", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
                            p = skip_ws(p + 3);
                            if (strncmp(p, "fn", 2) == 0 && !is_ident_char((unsigned char)p[2])) {
                                p = skip_ws(p + 2);
                                goto found_keyword;
                            }
                        }
                        continue;
                    }

                    /* Handle "let rec" specially (OCaml) */
                    if (strcmp(keyword, "let rec") == 0) {
                        if (strncmp(p, "let", 3) == 0 && !is_ident_char((unsigned char)p[3])) {
                            const char *after_let = skip_ws(p + 3);
                            if (strncmp(after_let, "rec", 3) == 0 && !is_ident_char((unsigned char)after_let[3])) {
                                p = skip_ws(after_let + 3);
                                goto found_keyword;
                            }
                        }
                        continue;
                    }

                    if (strncmp(p, keyword, kw_len) == 0 && !is_ident_char((unsigned char)p[kw_len])) {
                        p = skip_ws(p + kw_len);
                        goto found_keyword;
                    }
                }

                /* Try C-style function detection for C/C++/Java etc. */
                {
                    char *scope = extract_c_style_scope(def_line);
                    if (scope) {
                        return scope;
                    }
                }
                continue;

            found_keyword:
                /* Extract the name */
                if (is_ident_char((unsigned char)*p)) {
                    const char *name_start = p;
                    while (is_ident_char((unsigned char)*p)) p++;
                    size_t name_len = (size_t)(p - name_start);
                    return bore_strndup(name_start, name_len);
                }
            }

            /* If we didn't find a name, continue looking */
            brace_depth = 0;
        }
    }

    return NULL;
}
