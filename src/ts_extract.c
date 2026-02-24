/*
 * ts_extract.c - Tree-sitter based symbol and call graph extraction
 *
 * Uses tree-sitter AST queries to accurately extract:
 * - Function/method definitions
 * - Class/struct definitions
 * - Function calls and method invocations
 * - Import statements
 *
 * When compiled without USE_TREESITTER, provides stubs that return failure
 * so callers fall back to heuristic extraction.
 */

#include "ts_extract.h"
#include "bore.h"

#ifdef USE_TREESITTER

/* Disable typedef redefinition warning for tree-sitter header (C11 feature) */
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wtypedef-redefinition"
#endif
#include <tree_sitter/api.h>
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ============================================================================
 * Language function declarations (provided by grammar parsers)
 * ============================================================================ */

extern const TSLanguage *tree_sitter_c(void);
extern const TSLanguage *tree_sitter_cpp(void);
extern const TSLanguage *tree_sitter_go(void);
extern const TSLanguage *tree_sitter_python(void);
extern const TSLanguage *tree_sitter_javascript(void);
extern const TSLanguage *tree_sitter_typescript(void);
extern const TSLanguage *tree_sitter_rust(void);
extern const TSLanguage *tree_sitter_java(void);
extern const TSLanguage *tree_sitter_ocaml(void);
extern const TSLanguage *tree_sitter_ruby(void);
extern const TSLanguage *tree_sitter_php(void);
extern const TSLanguage *tree_sitter_lua(void);
extern const TSLanguage *tree_sitter_bash(void);
extern const TSLanguage *tree_sitter_swift(void);
extern const TSLanguage *tree_sitter_kotlin(void);
extern const TSLanguage *tree_sitter_scala(void);
extern const TSLanguage *tree_sitter_c_sharp(void);
extern const TSLanguage *tree_sitter_elixir(void);
extern const TSLanguage *tree_sitter_haskell(void);
extern const TSLanguage *tree_sitter_zig(void);

/* ============================================================================
 * Query strings for each language
 * ============================================================================ */

/* C definitions query */
static const char *QUERY_C_DEFS =
    /* Function definitions */
    "(function_definition"
    "  declarator: (function_declarator"
    "    declarator: (identifier) @name)) @definition.function\n"
    /* Function declarations (prototypes) */
    "(declaration"
    "  declarator: (function_declarator"
    "    declarator: (identifier) @name)) @declaration.function\n"
    /* Struct definitions */
    "(struct_specifier"
    "  name: (type_identifier) @name) @definition.struct\n"
    /* Enum definitions */
    "(enum_specifier"
    "  name: (type_identifier) @name) @definition.enum\n"
    /* Typedef */
    "(type_definition"
    "  declarator: (type_identifier) @name) @definition.type\n";

/* C calls query */
static const char *QUERY_C_CALLS =
    "(call_expression"
    "  function: (identifier) @name) @reference.call\n"
    "(call_expression"
    "  function: (field_expression"
    "    field: (field_identifier) @name)) @reference.call\n";

/* C imports query */
static const char *QUERY_C_IMPORTS =
    "(preproc_include"
    "  path: [(string_literal) (system_lib_string)] @name) @import\n";

/* Go definitions query */
static const char *QUERY_GO_DEFS =
    /* Function definitions */
    "(function_declaration"
    "  name: (identifier) @name) @definition.function\n"
    /* Method definitions */
    "(method_declaration"
    "  name: (field_identifier) @name) @definition.method\n"
    /* Type definitions */
    "(type_declaration"
    "  (type_spec"
    "    name: (type_identifier) @name)) @definition.type\n";

/* Go calls query */
static const char *QUERY_GO_CALLS =
    "(call_expression"
    "  function: (identifier) @name) @reference.call\n"
    "(call_expression"
    "  function: (selector_expression"
    "    field: (field_identifier) @name)) @reference.call\n";

/* Go imports query */
static const char *QUERY_GO_IMPORTS =
    "(import_spec"
    "  path: (interpreted_string_literal) @name) @import\n";

/* Python definitions query */
static const char *QUERY_PYTHON_DEFS =
    /* Function definitions */
    "(function_definition"
    "  name: (identifier) @name) @definition.function\n"
    /* Class definitions */
    "(class_definition"
    "  name: (identifier) @name) @definition.class\n";

/* Python calls query */
static const char *QUERY_PYTHON_CALLS =
    "(call"
    "  function: (identifier) @name) @reference.call\n"
    "(call"
    "  function: (attribute"
    "    attribute: (identifier) @name)) @reference.call\n";

/* Python imports query */
static const char *QUERY_PYTHON_IMPORTS =
    "(import_statement"
    "  name: (dotted_name) @name) @import\n"
    "(import_from_statement"
    "  module_name: (dotted_name) @name) @import\n";

/* JavaScript definitions query */
static const char *QUERY_JS_DEFS =
    /* Function declarations */
    "(function_declaration"
    "  name: (identifier) @name) @definition.function\n"
    /* Class declarations */
    "(class_declaration"
    "  name: (identifier) @name) @definition.class\n"
    /* Method definitions */
    "(method_definition"
    "  name: (property_identifier) @name) @definition.method\n"
    /* Arrow functions assigned to variables */
    "(variable_declarator"
    "  name: (identifier) @name"
    "  value: (arrow_function)) @definition.function\n"
    /* Function expressions assigned to variables */
    "(variable_declarator"
    "  name: (identifier) @name"
    "  value: (function_expression)) @definition.function\n";

/* TypeScript definitions query - TypeScript grammar differs from JavaScript */
static const char *QUERY_TS_DEFS =
    /* Function declarations */
    "(function_declaration"
    "  name: (identifier) @name) @definition.function\n"
    /* Method definitions */
    "(method_definition"
    "  name: (property_identifier) @name) @definition.method\n"
    /* Arrow functions assigned to variables */
    "(variable_declarator"
    "  name: (identifier) @name"
    "  value: (arrow_function)) @definition.function\n";

/* JavaScript/TypeScript calls query */
static const char *QUERY_JS_CALLS =
    "(call_expression"
    "  function: (identifier) @name) @reference.call\n"
    "(call_expression"
    "  function: (member_expression"
    "    property: (property_identifier) @name)) @reference.call\n";

/* JavaScript imports query */
static const char *QUERY_JS_IMPORTS =
    "(import_statement"
    "  source: (string) @name) @import\n"
    "(call_expression"
    "  function: (identifier) @fn (#eq? @fn \"require\")"
    "  arguments: (arguments (string) @name)) @import\n";

/* Rust definitions query */
static const char *QUERY_RUST_DEFS =
    /* Function definitions */
    "(function_item"
    "  name: (identifier) @name) @definition.function\n"
    /* Struct definitions */
    "(struct_item"
    "  name: (type_identifier) @name) @definition.struct\n"
    /* Enum definitions */
    "(enum_item"
    "  name: (type_identifier) @name) @definition.enum\n"
    /* Trait definitions */
    "(trait_item"
    "  name: (type_identifier) @name) @definition.interface\n"
    /* Impl blocks */
    "(impl_item"
    "  type: (type_identifier) @name) @definition.class\n"
    /* Type aliases */
    "(type_item"
    "  name: (type_identifier) @name) @definition.type\n";

/* Rust calls query */
static const char *QUERY_RUST_CALLS =
    "(call_expression"
    "  function: (identifier) @name) @reference.call\n"
    "(call_expression"
    "  function: (field_expression"
    "    field: (field_identifier) @name)) @reference.call\n"
    "(call_expression"
    "  function: (scoped_identifier"
    "    name: (identifier) @name)) @reference.call\n";

/* Rust imports query */
static const char *QUERY_RUST_IMPORTS =
    "(use_declaration"
    "  argument: (_) @name) @import\n";

/* Java definitions query */
static const char *QUERY_JAVA_DEFS =
    /* Method definitions */
    "(method_declaration"
    " name: (identifier) @name) @definition.method\n"
    /* Class definitions */
    "(class_declaration"
    " name: (identifier) @name) @definition.class\n"
    /* Interface definitions */
    "(interface_declaration"
    " name: (identifier) @name) @definition.interface\n"
    /* Enum definitions */
    "(enum_declaration"
    " name: (identifier) @name) @definition.enum\n";

/* Java calls query */
static const char *QUERY_JAVA_CALLS =
    "(method_invocation"
    "  name: (identifier) @name) @reference.call\n"
    "(object_creation_expression"
    "  type: (type_identifier) @name) @reference.call\n";

/* Java imports query */
static const char *QUERY_JAVA_IMPORTS =
    "(import_declaration"
    "  (scoped_identifier) @name) @import\n";

/* OCaml definitions query */
static const char *QUERY_OCAML_DEFS =
    /* Let bindings: let name = ... or let name args = ... */
    "(let_binding"
    "  pattern: (value_name) @name) @definition.function\n"
    /* Let bindings with value_pattern */
    "(let_binding"
    "  pattern: (value_pattern) @name) @definition.function\n"
    /* External declarations */
    "(external"
    "  (value_name) @name) @definition.function\n"
    /* Type definitions */
    "(type_binding"
    "  (type_constructor) @name) @definition.type\n"
    /* Module bindings */
    "(module_binding"
    "  (module_name) @name) @definition.module\n"
    /* Class bindings */
    "(class_binding"
    "  (class_name) @name) @definition.class\n";

/* OCaml calls query */
static const char *QUERY_OCAML_CALLS =
    /* Function application with value_path */
    "(application_expression"
    "  function: (value_path) @name) @reference.call\n";

/* OCaml imports query */
static const char *QUERY_OCAML_IMPORTS =
    "(open_statement"
    "  (module_path) @name) @import\n"
    "(include_statement"
    "  (module_expression) @name) @import\n";

/* Ruby definitions query */
static const char *QUERY_RUBY_DEFS =
    "(method"
    "  name: (identifier) @name) @definition.function\n"
    "(singleton_method"
    "  name: (identifier) @name) @definition.function\n"
    "(class"
    "  name: (constant) @name) @definition.class\n"
    "(module"
    "  name: (constant) @name) @definition.module\n";

/* Ruby calls query */
static const char *QUERY_RUBY_CALLS =
    "(call"
    "  method: (identifier) @name) @reference.call\n";

/* Ruby imports query */
static const char *QUERY_RUBY_IMPORTS =
    "(call"
    "  method: (identifier) @fn (#match? @fn \"^(require|require_relative|load)$\")"
    "  arguments: (argument_list (string (string_content) @name))) @import\n";

/* PHP definitions query */
static const char *QUERY_PHP_DEFS =
    "(function_definition"
    "  name: (name) @name) @definition.function\n"
    "(method_declaration"
    "  name: (name) @name) @definition.method\n"
    "(class_declaration"
    "  name: (name) @name) @definition.class\n"
    "(interface_declaration"
    "  name: (name) @name) @definition.interface\n"
    "(trait_declaration"
    "  name: (name) @name) @definition.class\n";

/* PHP calls query */
static const char *QUERY_PHP_CALLS =
    "(function_call_expression"
    "  function: (name) @name) @reference.call\n"
    "(member_call_expression"
    "  name: (name) @name) @reference.call\n";

/* PHP imports query */
static const char *QUERY_PHP_IMPORTS =
    "(namespace_use_clause"
    "  (qualified_name) @name) @import\n";

/* Lua definitions query - simplified */
static const char *QUERY_LUA_DEFS =
    "(function_declaration"
    "  name: (identifier) @name) @definition.function\n";

/* Lua calls query */
static const char *QUERY_LUA_CALLS =
    "(function_call"
    "  name: (identifier) @name) @reference.call\n";

/* Lua imports query */
static const char *QUERY_LUA_IMPORTS =
    "(function_call"
    "  name: (identifier) @fn (#eq? @fn \"require\")"
    "  arguments: (arguments (string) @name)) @import\n";

/* Bash definitions query */
static const char *QUERY_BASH_DEFS =
    "(function_definition"
    "  name: (word) @name) @definition.function\n";

/* Bash calls query */
static const char *QUERY_BASH_CALLS =
    "(command"
    "  name: (command_name (word) @name)) @reference.call\n";

/* Bash has no imports - returns NULL */

/* Swift definitions query - simplified for tree-sitter-swift grammar */
static const char *QUERY_SWIFT_DEFS =
    "(function_declaration"
    "  (simple_identifier) @name) @definition.function\n"
    "(class_declaration"
    "  (type_identifier) @name) @definition.class\n"
    "(protocol_declaration"
    "  (type_identifier) @name) @definition.interface\n";

/* Swift calls query */
static const char *QUERY_SWIFT_CALLS =
    "(call_expression"
    "  (simple_identifier) @name) @reference.call\n";

/* Swift imports query */
static const char *QUERY_SWIFT_IMPORTS =
    "(import_declaration"
    "  (identifier) @name) @import\n";

/* Kotlin definitions query */
static const char *QUERY_KOTLIN_DEFS =
    "(function_declaration"
    "  (simple_identifier) @name) @definition.function\n"
    "(class_declaration"
    "  (type_identifier) @name) @definition.class\n"
    "(object_declaration"
    "  (type_identifier) @name) @definition.class\n";

/* Kotlin calls query */
static const char *QUERY_KOTLIN_CALLS =
    "(call_expression"
    "  (simple_identifier) @name) @reference.call\n";

/* Kotlin imports query */
static const char *QUERY_KOTLIN_IMPORTS =
    "(import_header"
    "  (identifier) @name) @import\n";

/* Scala definitions query */
static const char *QUERY_SCALA_DEFS =
    "(function_definition"
    "  name: (identifier) @name) @definition.function\n"
    "(class_definition"
    "  name: (identifier) @name) @definition.class\n"
    "(object_definition"
    "  name: (identifier) @name) @definition.class\n"
    "(trait_definition"
    "  name: (identifier) @name) @definition.interface\n";

/* Scala calls query */
static const char *QUERY_SCALA_CALLS =
    "(call_expression"
    "  function: (identifier) @name) @reference.call\n";

/* Scala imports query */
static const char *QUERY_SCALA_IMPORTS =
    "(import_declaration"
    "  path: (identifier) @name) @import\n";

/* C# definitions query - uses field names from AST */
static const char *QUERY_CSHARP_DEFS =
    "(method_declaration"
    "  name: (identifier) @name) @definition.method\n"
    "(class_declaration"
    "  name: (identifier) @name) @definition.class\n";

/* C# calls query - invocation_expression has function: field */
static const char *QUERY_CSHARP_CALLS =
    "(invocation_expression"
    "  function: (identifier) @name) @reference.call\n"
    "(invocation_expression"
    "  function: (member_access_expression"
    "    name: (identifier) @name)) @reference.call\n";

/* C# imports query */
static const char *QUERY_CSHARP_IMPORTS =
    "(using_directive"
    "  (identifier) @name) @import\n";

/* Elixir definitions query - captures @kw to filter for def/defp in C code */
static const char *QUERY_ELIXIR_DEFS =
    "(call"
    "  target: (identifier) @kw"
    "  (arguments"
    "    (call"
    "      target: (identifier) @name))) @definition.function\n"
    "(call"
    "  target: (identifier) @kw"
    "  (arguments"
    "    . (identifier) @name)) @definition.function\n";

/* Elixir calls query - captures target, filter keywords in C code */
static const char *QUERY_ELIXIR_CALLS =
    "(call"
    "  target: (identifier) @name) @reference.call\n";

/* Elixir imports query */
static const char *QUERY_ELIXIR_IMPORTS = NULL;

/* Haskell definitions query - uses field names from AST */
static const char *QUERY_HASKELL_DEFS =
    "(function"
    "  name: (variable) @name) @definition.function\n"
    "(signature"
    "  name: (variable) @name) @declaration.function\n"
    "(bind"
    "  name: (variable) @name) @definition.function\n";

/* Haskell calls query - apply node has function: field */
static const char *QUERY_HASKELL_CALLS =
    "(apply"
    "  function: (variable) @name) @reference.call\n";

/* Haskell imports query */
static const char *QUERY_HASKELL_IMPORTS =
    "(import"
    "  module: (module) @name) @import\n";

/* Zig definitions query - uses field names from AST */
static const char *QUERY_ZIG_DEFS =
    "(function_declaration"
    "  name: (identifier) @name) @definition.function\n";

/* Zig calls query - call_expression has function: field */
static const char *QUERY_ZIG_CALLS =
    "(call_expression"
    "  function: (identifier) @name) @reference.call\n";

/* Zig imports query - @import builtin */
static const char *QUERY_ZIG_IMPORTS = NULL;

/* ============================================================================
 * Parser and query state
 * ============================================================================ */

typedef struct {
    TSParser *parser;
    TSQuery *defs_query;
    TSQuery *calls_query;
    TSQuery *imports_query;
    uint32_t name_capture_idx_defs;
    uint32_t name_capture_idx_calls;
    uint32_t name_capture_idx_imports;
} lang_state_t;

/* Parser states for each language */
static lang_state_t lang_states[BORE_LANG_COUNT];
static bool ts_initialized = false;

/* ============================================================================
 * Helper functions
 * ============================================================================ */

static const TSLanguage *get_ts_language(bore_lang_t lang)
{
    switch (lang) {
    case BORE_LANG_C:          return tree_sitter_c();
    case BORE_LANG_CPP:        return tree_sitter_cpp();
    case BORE_LANG_GO:         return tree_sitter_go();
    case BORE_LANG_PYTHON:     return tree_sitter_python();
    case BORE_LANG_JAVASCRIPT: return tree_sitter_javascript();
    case BORE_LANG_TYPESCRIPT: return tree_sitter_typescript();
    case BORE_LANG_RUST:       return tree_sitter_rust();
    case BORE_LANG_JAVA:       return tree_sitter_java();
    case BORE_LANG_OCAML:      return tree_sitter_ocaml();
    case BORE_LANG_RUBY:       return tree_sitter_ruby();
    case BORE_LANG_PHP:        return tree_sitter_php();
    case BORE_LANG_LUA:        return tree_sitter_lua();
    case BORE_LANG_SHELL:      return tree_sitter_bash();
    case BORE_LANG_SWIFT:      return tree_sitter_swift();
    case BORE_LANG_KOTLIN:     return tree_sitter_kotlin();
    case BORE_LANG_SCALA:      return tree_sitter_scala();
    case BORE_LANG_CSHARP:     return tree_sitter_c_sharp();
    case BORE_LANG_ELIXIR:     return tree_sitter_elixir();
    case BORE_LANG_HASKELL:    return tree_sitter_haskell();
    case BORE_LANG_ZIG:        return tree_sitter_zig();
    case BORE_LANG_UNKNOWN:
    case BORE_LANG_COUNT:
    default:                   return NULL;
    }
}

static const char *get_defs_query(bore_lang_t lang)
{
    switch (lang) {
    case BORE_LANG_C:
    case BORE_LANG_CPP:        return QUERY_C_DEFS;
    case BORE_LANG_GO:         return QUERY_GO_DEFS;
    case BORE_LANG_PYTHON:     return QUERY_PYTHON_DEFS;
    case BORE_LANG_JAVASCRIPT: return QUERY_JS_DEFS;
    case BORE_LANG_TYPESCRIPT: return QUERY_TS_DEFS;
    case BORE_LANG_RUST:       return QUERY_RUST_DEFS;
    case BORE_LANG_JAVA:       return QUERY_JAVA_DEFS;
    case BORE_LANG_OCAML:      return QUERY_OCAML_DEFS;
    case BORE_LANG_RUBY:       return QUERY_RUBY_DEFS;
    case BORE_LANG_PHP:        return QUERY_PHP_DEFS;
    case BORE_LANG_LUA:        return QUERY_LUA_DEFS;
    case BORE_LANG_SHELL:      return QUERY_BASH_DEFS;
    case BORE_LANG_SWIFT:      return QUERY_SWIFT_DEFS;
    case BORE_LANG_KOTLIN:     return QUERY_KOTLIN_DEFS;
    case BORE_LANG_SCALA:      return QUERY_SCALA_DEFS;
    case BORE_LANG_CSHARP:     return QUERY_CSHARP_DEFS;
    case BORE_LANG_ELIXIR:     return QUERY_ELIXIR_DEFS;
    case BORE_LANG_HASKELL:    return QUERY_HASKELL_DEFS;
    case BORE_LANG_ZIG:        return QUERY_ZIG_DEFS;
    case BORE_LANG_UNKNOWN:
    case BORE_LANG_COUNT:
    default:                   return NULL;
    }
}

static const char *get_calls_query(bore_lang_t lang)
{
    switch (lang) {
    case BORE_LANG_C:
    case BORE_LANG_CPP:        return QUERY_C_CALLS;
    case BORE_LANG_GO:         return QUERY_GO_CALLS;
    case BORE_LANG_PYTHON:     return QUERY_PYTHON_CALLS;
    case BORE_LANG_JAVASCRIPT:
    case BORE_LANG_TYPESCRIPT: return QUERY_JS_CALLS;
    case BORE_LANG_RUST:       return QUERY_RUST_CALLS;
    case BORE_LANG_JAVA:       return QUERY_JAVA_CALLS;
    case BORE_LANG_OCAML:      return QUERY_OCAML_CALLS;
    case BORE_LANG_RUBY:       return QUERY_RUBY_CALLS;
    case BORE_LANG_PHP:        return QUERY_PHP_CALLS;
    case BORE_LANG_LUA:        return QUERY_LUA_CALLS;
    case BORE_LANG_SHELL:      return QUERY_BASH_CALLS;
    case BORE_LANG_SWIFT:      return QUERY_SWIFT_CALLS;
    case BORE_LANG_KOTLIN:     return QUERY_KOTLIN_CALLS;
    case BORE_LANG_SCALA:      return QUERY_SCALA_CALLS;
    case BORE_LANG_CSHARP:     return QUERY_CSHARP_CALLS;
    case BORE_LANG_ELIXIR:     return QUERY_ELIXIR_CALLS;
    case BORE_LANG_HASKELL:    return QUERY_HASKELL_CALLS;
    case BORE_LANG_ZIG:        return QUERY_ZIG_CALLS;
    case BORE_LANG_UNKNOWN:
    case BORE_LANG_COUNT:
    default:                   return NULL;
    }
}

static const char *get_imports_query(bore_lang_t lang)
{
    switch (lang) {
    case BORE_LANG_C:
    case BORE_LANG_CPP:        return QUERY_C_IMPORTS;
    case BORE_LANG_GO:         return QUERY_GO_IMPORTS;
    case BORE_LANG_PYTHON:     return QUERY_PYTHON_IMPORTS;
    case BORE_LANG_JAVASCRIPT:
    case BORE_LANG_TYPESCRIPT: return QUERY_JS_IMPORTS;
    case BORE_LANG_RUST:       return QUERY_RUST_IMPORTS;
    case BORE_LANG_JAVA:       return QUERY_JAVA_IMPORTS;
    case BORE_LANG_OCAML:      return QUERY_OCAML_IMPORTS;
    case BORE_LANG_RUBY:       return QUERY_RUBY_IMPORTS;
    case BORE_LANG_PHP:        return QUERY_PHP_IMPORTS;
    case BORE_LANG_LUA:        return QUERY_LUA_IMPORTS;
    case BORE_LANG_SWIFT:      return QUERY_SWIFT_IMPORTS;
    case BORE_LANG_KOTLIN:     return QUERY_KOTLIN_IMPORTS;
    case BORE_LANG_SCALA:      return QUERY_SCALA_IMPORTS;
    case BORE_LANG_CSHARP:     return QUERY_CSHARP_IMPORTS;
    case BORE_LANG_ELIXIR:     return QUERY_ELIXIR_IMPORTS;
    case BORE_LANG_HASKELL:    return QUERY_HASKELL_IMPORTS;
    case BORE_LANG_ZIG:        return QUERY_ZIG_IMPORTS;
    /* No imports for these */
    case BORE_LANG_SHELL:
    case BORE_LANG_UNKNOWN:
    case BORE_LANG_COUNT:
    default:                   return NULL;
    }
}

/* Initialize a single language */
static int init_language(bore_lang_t lang)
{
    const TSLanguage *ts_lang = get_ts_language(lang);
    if (!ts_lang) {
        /* Expected for languages without tree-sitter support */
        return -1;
    }

    lang_state_t *state = &lang_states[lang];

    /* Create parser */
    state->parser = ts_parser_new();
    if (!state->parser) return -1;

    if (!ts_parser_set_language(state->parser, ts_lang)) {
        ts_parser_delete(state->parser);
        state->parser = NULL;
        return -1;
    }

    /* Create queries */
    uint32_t error_offset;
    TSQueryError error_type;

    const char *defs_query_str = get_defs_query(lang);
    if (defs_query_str) {
        state->defs_query = ts_query_new(ts_lang, defs_query_str,
                                         (uint32_t)strlen(defs_query_str),
                                         &error_offset, &error_type);
        if (!state->defs_query && error_type != TSQueryErrorNone) {
            static const char *lang_names[] = {"?","C","CPP","GO","PY","JS","TS","RUST","JAVA","RUBY","PHP","SWIFT","KT","SCALA","LUA","SH","ML","CS","EX","HS","ZIG"};
            fprintf(stderr, "QUERY ERR: %s defs at %u type=%d\n", lang_names[lang], error_offset, error_type);
        }
        if (state->defs_query) {
            /* Find "name" capture index */
            uint32_t capture_count = ts_query_capture_count(state->defs_query);
            for (uint32_t i = 0; i < capture_count; i++) {
                uint32_t len;
                const char *name = ts_query_capture_name_for_id(state->defs_query, i, &len);
                if (len == 4 && strncmp(name, "name", 4) == 0) {
                    state->name_capture_idx_defs = i;
                    break;
                }
            }
        }
    }

    const char *calls_query_str = get_calls_query(lang);
    if (calls_query_str) {
        state->calls_query = ts_query_new(ts_lang, calls_query_str,
                                          (uint32_t)strlen(calls_query_str),
                                          &error_offset, &error_type);
        if (state->calls_query) {
            uint32_t capture_count = ts_query_capture_count(state->calls_query);
            for (uint32_t i = 0; i < capture_count; i++) {
                uint32_t len;
                const char *name = ts_query_capture_name_for_id(state->calls_query, i, &len);
                if (len == 4 && strncmp(name, "name", 4) == 0) {
                    state->name_capture_idx_calls = i;
                    break;
                }
            }
        }
    }

    const char *imports_query_str = get_imports_query(lang);
    if (imports_query_str) {
        state->imports_query = ts_query_new(ts_lang, imports_query_str,
                                            (uint32_t)strlen(imports_query_str),
                                            &error_offset, &error_type);
        if (state->imports_query) {
            uint32_t capture_count = ts_query_capture_count(state->imports_query);
            for (uint32_t i = 0; i < capture_count; i++) {
                uint32_t len;
                const char *name = ts_query_capture_name_for_id(state->imports_query, i, &len);
                if (len == 4 && strncmp(name, "name", 4) == 0) {
                    state->name_capture_idx_imports = i;
                    break;
                }
            }
        }
    }

    return 0;
}

/* Cleanup a single language */
static void cleanup_language(bore_lang_t lang)
{
    lang_state_t *state = &lang_states[lang];

    if (state->defs_query) {
        ts_query_delete(state->defs_query);
        state->defs_query = NULL;
    }
    if (state->calls_query) {
        ts_query_delete(state->calls_query);
        state->calls_query = NULL;
    }
    if (state->imports_query) {
        ts_query_delete(state->imports_query);
        state->imports_query = NULL;
    }
    if (state->parser) {
        ts_parser_delete(state->parser);
        state->parser = NULL;
    }
}

/* Map capture name suffix to symbol kind */
static bore_sym_kind_t capture_to_kind(const char *capture_name, uint32_t len)
{
    /* Skip "definition." or "declaration." prefix */
    const char *suffix = capture_name;
    uint32_t suffix_len = len;

    const char *dot = memchr(capture_name, '.', len);
    if (dot) {
        suffix = dot + 1;
        suffix_len = len - (uint32_t)(suffix - capture_name);
    }

    if (suffix_len == 8 && strncmp(suffix, "function", 8) == 0) return BORE_SYM_FUNCTION;
    if (suffix_len == 6 && strncmp(suffix, "method", 6) == 0) return BORE_SYM_METHOD;
    if (suffix_len == 5 && strncmp(suffix, "class", 5) == 0) return BORE_SYM_CLASS;
    if (suffix_len == 6 && strncmp(suffix, "struct", 6) == 0) return BORE_SYM_STRUCT;
    if (suffix_len == 9 && strncmp(suffix, "interface", 9) == 0) return BORE_SYM_INTERFACE;
    if (suffix_len == 4 && strncmp(suffix, "type", 4) == 0) return BORE_SYM_TYPE;
    if (suffix_len == 4 && strncmp(suffix, "enum", 4) == 0) return BORE_SYM_TYPE;
    if (suffix_len == 6 && strncmp(suffix, "module", 6) == 0) return BORE_SYM_MODULE;

    return BORE_SYM_UNKNOWN;
}

/* ============================================================================
 * Public API
 * ============================================================================ */

int bore_ts_init(void)
{
    if (ts_initialized) return 0;

    memset(lang_states, 0, sizeof(lang_states));

    /* Initialize each language (failures are OK - language will use fallback) */
    for (int i = 0; i < BORE_LANG_COUNT; i++) {
        init_language((bore_lang_t)i);
    }

    ts_initialized = true;
    return 0;
}

void bore_ts_cleanup(void)
{
    if (!ts_initialized) return;

    for (int i = 0; i < BORE_LANG_COUNT; i++) {
        cleanup_language((bore_lang_t)i);
    }

    ts_initialized = false;
}

bool bore_ts_supported(bore_lang_t lang)
{
    if (!ts_initialized) return false;
    if (lang < 0 || lang >= BORE_LANG_COUNT) return false;
    return lang_states[lang].parser != NULL;
}

/* ============================================================================
 * Symbol extraction implementation
 * ============================================================================ */

/* Symbol hash table for quick lookup during call graph building */
#define EXTRACT_HASH_SIZE 1024

typedef struct extract_sym {
    char *name;
    bore_sym_kind_t kind;
    int line;
    struct extract_sym *next;       /* Hash table chain */
    struct extract_sym *all_next;   /* All symbols list (for enclosing lookup) */
} extract_sym_t;

typedef struct {
    extract_sym_t *table[EXTRACT_HASH_SIZE];
    extract_sym_t *all_funcs;  /* List of all function/method symbols */
} extract_state_t;

static unsigned int hash_str(const char *s)
{
    unsigned int h = 5381;
    int c;
    while ((c = (unsigned char)*s++)) {
        h = ((h << 5) + h) + (unsigned int)c;
    }
    return h % EXTRACT_HASH_SIZE;
}

static void extract_state_add(extract_state_t *state, const char *name,
                              bore_sym_kind_t kind, int line)
{
    unsigned int h = hash_str(name);

    extract_sym_t *sym = bore_calloc(1, sizeof(*sym));
    sym->name = bore_strdup(name);
    sym->kind = kind;
    sym->line = line;
    sym->next = state->table[h];
    state->table[h] = sym;

    /* Track functions/methods for enclosing lookup */
    if (kind == BORE_SYM_FUNCTION || kind == BORE_SYM_METHOD) {
        sym->all_next = state->all_funcs;
        state->all_funcs = sym;
    }
}

static extract_sym_t *extract_state_find_enclosing(extract_state_t *state, int line)
{
    /* Find the function/method with the largest line <= target line */
    extract_sym_t *best = NULL;
    for (extract_sym_t *s = state->all_funcs; s; s = s->all_next) {
        if (s->line > 0 && s->line < line) {
            if (!best || s->line > best->line) {
                best = s;
            }
        }
    }
    return best;
}

static void extract_state_free(extract_state_t *state)
{
    for (int i = 0; i < EXTRACT_HASH_SIZE; i++) {
        extract_sym_t *s = state->table[i];
        while (s) {
            extract_sym_t *next = s->next;
            free(s->name);
            free(s);
            s = next;
        }
    }
}

/* Forward declarations for index manipulation */
static bore_symbol_t *symbol_new(const char *name, bore_sym_kind_t kind,
                                  const char *file_path, int line);
static void index_add_symbol(bore_symbol_index_t *idx, bore_symbol_t *sym);
static void index_add_call_edge(bore_symbol_index_t *idx,
                                 bore_symbol_t *caller, bore_symbol_t *callee,
                                 const char *file_path, int line);
static void index_add_import_edge(bore_symbol_index_t *idx,
                                   const char *importer, const char *imported,
                                   int line);

/* These are defined in symbols.c - we need to either expose them or duplicate */
/* For now, we'll include the implementation here as static functions */

static unsigned int idx_hash_name(const char *name)
{
    unsigned int hash = 5381;
    int c;
    while ((c = (unsigned char)*name++)) {
        hash = ((hash << 5) + hash) + (unsigned int)c;
    }
    return hash % 4096;  /* SYMBOL_HASH_SIZE from symbols.c */
}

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

static void index_add_symbol(bore_symbol_index_t *idx, bore_symbol_t *sym)
{
    unsigned int h = idx_hash_name(sym->name);
    sym->next = idx->symbols[h];
    idx->symbols[h] = sym;
    idx->symbol_count++;
}

static bore_symbol_t *index_find_symbol(bore_symbol_index_t *idx, const char *name)
{
    unsigned int h = idx_hash_name(name);
    for (bore_symbol_t *s = idx->symbols[h]; s; s = s->next) {
        if (strcmp(s->name, name) == 0) return s;
    }
    return NULL;
}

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

/* Strip quotes from string literals */
static char *strip_quotes(const char *s, uint32_t len)
{
    if (len >= 2 && (s[0] == '"' || s[0] == '\'' || s[0] == '`')) {
        return bore_strndup(s + 1, len - 2);
    }
    return bore_strndup(s, len);
}

int bore_ts_extract_symbols(const char *path, bore_symbol_index_t *idx)
{
    bore_lang_t lang = bore_detect_language(path);
    if (!bore_ts_supported(lang)) {
        return -1;  /* Caller should fall back to heuristics */
    }

    /* Read file contents */
    size_t len;
    char *source = bore_read_file(path, &len);
    if (!source) return -1;

    lang_state_t *state = &lang_states[lang];

    /* Parse the file */
    TSTree *tree = ts_parser_parse_string(state->parser, NULL, source, (uint32_t)len);
    if (!tree) {
        free(source);
        return -1;
    }

    TSNode root = ts_tree_root_node(tree);
    extract_state_t extract_state;
    memset(&extract_state, 0, sizeof(extract_state));

    /* Phase 1: Extract definitions */
    if (state->defs_query) {
        TSQueryCursor *cursor = ts_query_cursor_new();
        ts_query_cursor_exec(cursor, state->defs_query, root);

        TSQueryMatch match;
        while (ts_query_cursor_next_match(cursor, &match)) {
            const char *name_text = NULL;
            uint32_t name_len = 0;
            uint32_t name_line = 0;
            bore_sym_kind_t kind = BORE_SYM_UNKNOWN;
            const char *kw_text = NULL;
            uint32_t kw_len = 0;

            for (uint16_t i = 0; i < match.capture_count; i++) {
                TSQueryCapture capture = match.captures[i];
                uint32_t cap_len;
                const char *cap_name = ts_query_capture_name_for_id(
                    state->defs_query, capture.index, &cap_len);

                if (capture.index == state->name_capture_idx_defs) {
                    /* This is the name capture */
                    TSNode node = capture.node;
                    uint32_t start = ts_node_start_byte(node);
                    uint32_t end = ts_node_end_byte(node);
                    name_text = source + start;
                    name_len = end - start;
                    TSPoint point = ts_node_start_point(node);
                    name_line = point.row + 1;
                } else if (strncmp(cap_name, "definition.", 11) == 0 ||
                           strncmp(cap_name, "declaration.", 12) == 0) {
                    kind = capture_to_kind(cap_name, cap_len);
                } else if (cap_len == 2 && strncmp(cap_name, "kw", 2) == 0) {
                    /* Elixir: capture the keyword (def/defp) */
                    TSNode node = capture.node;
                    uint32_t start = ts_node_start_byte(node);
                    uint32_t end = ts_node_end_byte(node);
                    kw_text = source + start;
                    kw_len = end - start;
                }
            }

            /* Elixir filter: only accept def/defp */
            if (lang == BORE_LANG_ELIXIR && kw_text) {
                if (!((kw_len == 3 && strncmp(kw_text, "def", 3) == 0) ||
                      (kw_len == 4 && strncmp(kw_text, "defp", 4) == 0))) {
                    continue;  /* Skip non-def/defp */
                }
            }

            if (name_text && name_len > 0 && kind != BORE_SYM_UNKNOWN) {
                char *name = bore_strndup(name_text, name_len);

                /* Add to index */
                bore_symbol_t *sym = symbol_new(name, kind, path, (int)name_line);
                index_add_symbol(idx, sym);

                /* Track for call graph building */
                extract_state_add(&extract_state, name, kind, (int)name_line);

                free(name);
            }
        }

        ts_query_cursor_delete(cursor);
    }

    /* Phase 2: Extract calls */
    if (state->calls_query) {
        TSQueryCursor *cursor = ts_query_cursor_new();
        ts_query_cursor_exec(cursor, state->calls_query, root);

        TSQueryMatch match;
        while (ts_query_cursor_next_match(cursor, &match)) {
            for (uint16_t i = 0; i < match.capture_count; i++) {
                TSQueryCapture capture = match.captures[i];

                if (capture.index == state->name_capture_idx_calls) {
                    TSNode node = capture.node;
                    uint32_t start = ts_node_start_byte(node);
                    uint32_t end = ts_node_end_byte(node);
                    const char *name_text = source + start;
                    uint32_t name_len = end - start;
                    TSPoint point = ts_node_start_point(node);
                    int line = (int)point.row + 1;

                    char *callee_name = bore_strndup(name_text, name_len);

                    /* Elixir filter: skip macro/keyword calls */
                    if (lang == BORE_LANG_ELIXIR) {
                        static const char *elixir_keywords[] = {
                            "def", "defp", "defmodule", "defmacro", "defmacrop",
                            "defstruct", "defprotocol", "defimpl", "defguard",
                            "use", "import", "require", "alias", NULL
                        };
                        bool skip = false;
                        for (const char **kw = elixir_keywords; *kw; kw++) {
                            if (strcmp(callee_name, *kw) == 0) {
                                skip = true;
                                break;
                            }
                        }
                        if (skip) {
                            free(callee_name);
                            continue;
                        }
                    }

                    /* Find enclosing function */
                    extract_sym_t *caller_sym = extract_state_find_enclosing(&extract_state, line);
                    if (caller_sym) {
                        /* Find or create caller symbol in index */
                        bore_symbol_t *caller = index_find_symbol(idx, caller_sym->name);
                        if (!caller) {
                            caller = symbol_new(caller_sym->name, caller_sym->kind, path, caller_sym->line);
                            index_add_symbol(idx, caller);
                        }

                        /* Find or create callee symbol */
                        bore_symbol_t *callee = index_find_symbol(idx, callee_name);
                        if (!callee) {
                            callee = symbol_new(callee_name, BORE_SYM_FUNCTION, "", 0);
                            index_add_symbol(idx, callee);
                        }

                        index_add_call_edge(idx, caller, callee, path, line);
                    }

                    free(callee_name);
                }
            }
        }

        ts_query_cursor_delete(cursor);
    }

    /* Phase 3: Extract imports */
    if (state->imports_query) {
        TSQueryCursor *cursor = ts_query_cursor_new();
        ts_query_cursor_exec(cursor, state->imports_query, root);

        TSQueryMatch match;
        while (ts_query_cursor_next_match(cursor, &match)) {
            for (uint16_t i = 0; i < match.capture_count; i++) {
                TSQueryCapture capture = match.captures[i];

                if (capture.index == state->name_capture_idx_imports) {
                    TSNode node = capture.node;
                    uint32_t start = ts_node_start_byte(node);
                    uint32_t end = ts_node_end_byte(node);
                    const char *name_text = source + start;
                    uint32_t name_len = end - start;
                    TSPoint point = ts_node_start_point(node);
                    int line = (int)point.row + 1;

                    char *imported = strip_quotes(name_text, name_len);
                    index_add_import_edge(idx, path, imported, line);
                    free(imported);
                }
            }
        }

        ts_query_cursor_delete(cursor);
    }

    extract_state_free(&extract_state);
    ts_tree_delete(tree);
    free(source);

    return 0;
}

#else /* !USE_TREESITTER */

int bore_ts_init(void) { return 0; }
void bore_ts_cleanup(void) {}
bool bore_ts_supported(bore_lang_t lang) { (void)lang; return false; }
int bore_ts_extract_symbols(const char *path, bore_symbol_index_t *idx)
{
    (void)path; (void)idx;
    return -1;
}

#endif /* USE_TREESITTER */
