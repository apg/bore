/*
 * addendum.c - Programmer's terminology synonyms for bore
 *
 * This provides domain-specific synonyms that WordNet doesn't know about:
 * - Abbreviations (fn, func, function)
 * - Programming concepts (iterate, loop, traverse)
 * - Common misspellings and variations
 *
 * Supports local addendum files at .bore/addendum in project root.
 * Format: one synonym group per line, comma-separated
 *   # This is a comment
 *   get,fetch,retrieve,obtain
 *   config,configuration,settings,cfg
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>

/* Maximum words per synonym group */
#define MAX_GROUP_SIZE 16

/* Maximum local groups from .bore/addendum */
#define MAX_LOCAL_GROUPS 256

/*
 * Built-in synonym groups - each array is a set of equivalent terms.
 * First term in each group is the "canonical" form.
 */
static const char *builtin_groups[][MAX_GROUP_SIZE] = {
    /* Abbreviations */
    {"function", "func", "fn", "fun", "method", "procedure", "proc", "routine", "subroutine", NULL},
    {"string", "str", "text", NULL},
    {"array", "arr", "list", "slice", "vec", "vector", NULL},
    {"buffer", "buf", "buff", NULL},
    {"number", "num", "integer", "int", "float", "double", NULL},
    {"boolean", "bool", "flag", NULL},
    {"character", "char", "chr", NULL},
    {"pointer", "ptr", "ref", "reference", NULL},
    {"constant", "const", "readonly", NULL},
    {"variable", "var", "val", NULL},
    {"parameter", "param", "arg", "argument", NULL},
    {"return", "ret", "result", "output", NULL},
    {"object", "obj", "instance", NULL},
    {"property", "prop", "attribute", "attr", "field", "member", NULL},
    {"dictionary", "dict", "map", "hash", "hashmap", "hashtable", "table", NULL},
    {"configuration", "config", "conf", "cfg", "settings", "options", "prefs", "preferences", NULL},
    {"environment", "env", "environ", NULL},
    {"directory", "dir", "folder", "path", NULL},
    {"temporary", "temp", "tmp", NULL},
    {"maximum", "max", NULL},
    {"minimum", "min", NULL},
    {"length", "len", "size", "count", NULL},
    {"index", "idx", "i", "pos", "position", NULL},
    {"message", "msg", NULL},
    {"information", "info", NULL},
    {"database", "db", NULL},
    {"source", "src", NULL},
    {"destination", "dest", "dst", "target", NULL},
    {"previous", "prev", "prior", NULL},
    {"current", "cur", "curr", NULL},
    {"context", "ctx", NULL},
    {"transaction", "tx", "txn", NULL},
    {"request", "req", NULL},
    {"response", "resp", "res", NULL},
    {"document", "doc", NULL},
    {"memory", "mem", NULL},
    {"allocate", "alloc", "malloc", NULL},
    {"deallocate", "dealloc", "free", "release", NULL},
    {"library", "lib", NULL},
    {"binary", "bin", NULL},
    {"executable", "exec", "exe", NULL},
    {"expression", "expr", "exp", NULL},
    {"statement", "stmt", NULL},
    {"declaration", "decl", NULL},
    {"definition", "def", NULL},
    {"implementation", "impl", NULL},
    {"specification", "spec", NULL},
    {"utility", "util", "utils", "helper", "helpers", NULL},
    {"manager", "mgr", NULL},
    {"handler", "hdlr", NULL},
    {"callback", "cb", NULL},
    {"iterator", "iter", NULL},
    {"generator", "gen", NULL},
    {"accumulator", "acc", NULL},
    {"separator", "sep", "delim", "delimiter", NULL},
    {"extension", "ext", NULL},
    {"standard", "std", NULL},
    {"original", "orig", NULL},
    {"calculate", "calc", "compute", NULL},
    {"initialize", "init", "setup", NULL},
    {"terminate", "term", "shutdown", "cleanup", NULL},
    {"synchronize", "sync", NULL},
    {"asynchronous", "async", NULL},

    /* CRUD operations */
    {"create", "make", "new", "add", "insert", "build", "construct", NULL},
    {"read", "get", "fetch", "retrieve", "obtain", "acquire", "load", "find", "lookup", "query", NULL},
    {"update", "set", "modify", "change", "edit", "alter", "patch", NULL},
    {"delete", "remove", "erase", "destroy", "drop", "clear", "purge", "unset", NULL},

    /* Iteration */
    {"iterate", "loop", "traverse", "walk", "scan", "enumerate", NULL},
    {"foreach", "each", "every", "all", NULL},

    /* Flow control */
    {"condition", "if", "when", "check", "test", NULL},
    {"otherwise", "else", "default", "fallback", NULL},
    {"continue", "next", "skip", NULL},
    {"break", "exit", "stop", "abort", "halt", NULL},

    /* Error handling */
    {"error", "err", "exception", "fault", "failure", "fail", NULL},
    {"warning", "warn", "caution", NULL},
    {"success", "ok", "okay", "pass", NULL},
    {"invalid", "illegal", "bad", "wrong", "incorrect", NULL},
    {"valid", "legal", "good", "correct", NULL},
    {"throw", "raise", "panic", NULL},
    {"catch", "handle", "rescue", "except", NULL},
    {"try", "attempt", NULL},

    /* Authentication/Authorization */
    {"authenticate", "auth", "login", "signin", "signon", NULL},
    {"authorize", "authz", "permission", "permit", NULL},
    {"password", "passwd", "pwd", "pass", "secret", NULL},
    {"username", "user", "uname", "login", NULL},
    {"credential", "cred", "creds", NULL},
    {"token", "tok", "jwt", "bearer", NULL},
    {"session", "sess", NULL},

    /* Network/HTTP */
    {"connection", "conn", "connect", "link", NULL},
    {"disconnect", "close", "end", "hangup", NULL},
    {"address", "addr", "ip", NULL},
    {"port", "pt", NULL},
    {"server", "srv", "serv", NULL},
    {"client", "cli", NULL},
    {"socket", "sock", NULL},
    {"protocol", "proto", NULL},
    {"hypertext", "http", "https", NULL},
    {"secure", "ssl", "tls", NULL},
    {"header", "hdr", NULL},
    {"body", "payload", "content", "data", NULL},
    {"endpoint", "route", "path", "url", "uri", NULL},

    /* Data structures */
    {"node", "element", "item", "entry", NULL},
    {"key", "k", NULL},
    {"value", "val", "v", NULL},
    {"pair", "tuple", "kv", NULL},
    {"queue", "fifo", NULL},
    {"stack", "lifo", "push", "pop", NULL},
    {"tree", "trie", NULL},
    {"graph", "network", NULL},
    {"edge", "link", "arc", NULL},
    {"vertex", "node", "point", NULL},

    /* Files */
    {"file", "f", NULL},
    {"open", "fopen", NULL},
    {"close", "fclose", NULL},
    {"write", "fwrite", "output", "print", "emit", NULL},
    {"append", "push", "add", NULL},
    {"seek", "fseek", "position", NULL},
    {"flush", "fflush", NULL},

    /* Concurrency */
    {"thread", "thd", "thr", NULL},
    {"process", "proc", "pid", NULL},
    {"mutex", "lock", "mtx", NULL},
    {"semaphore", "sem", NULL},
    {"channel", "chan", "ch", NULL},
    {"goroutine", "coroutine", "fiber", "task", NULL},
    {"spawn", "fork", "start", "launch", NULL},
    {"join", "wait", "await", NULL},
    {"signal", "sig", NULL},

    /* Testing */
    {"test", "spec", "check", "verify", NULL},
    {"assert", "expect", "should", "must", NULL},
    {"mock", "fake", "stub", "spy", NULL},
    {"fixture", "setup", NULL},
    {"benchmark", "bench", "perf", "performance", NULL},

    /* Logging */
    {"log", "logger", "logging", NULL},
    {"debug", "dbg", "trace", NULL},
    {"verbose", "v", NULL},
    {"quiet", "silent", "q", NULL},

    /* Version control */
    {"commit", "checkin", "ci", NULL},
    {"checkout", "co", NULL},
    {"branch", "br", NULL},
    {"merge", "join", NULL},
    {"revert", "undo", "rollback", NULL},

    /* Common actions */
    {"enable", "activate", "on", "start", NULL},
    {"disable", "deactivate", "off", "stop", NULL},
    {"toggle", "switch", "flip", NULL},
    {"register", "signup", "enroll", NULL},
    {"unregister", "unsubscribe", "remove", NULL},
    {"subscribe", "listen", "watch", "observe", NULL},
    {"notify", "emit", "signal", "trigger", "fire", "dispatch", NULL},
    {"parse", "analyze", "process", "tokenize", NULL},
    {"format", "fmt", "pretty", "beautify", NULL},
    {"serialize", "marshal", "encode", "stringify", NULL},
    {"deserialize", "unmarshal", "decode", "parse", NULL},
    {"compress", "zip", "gzip", "deflate", NULL},
    {"decompress", "unzip", "gunzip", "inflate", NULL},
    {"encrypt", "cipher", "encode", NULL},
    {"decrypt", "decipher", "decode", NULL},
    {"encode", "enc", NULL},
    {"decode", "dec", NULL},
    {"validate", "verify", "check", "lint", NULL},
    {"sanitize", "clean", "escape", "filter", NULL},
    {"transform", "convert", "map", "translate", NULL},
    {"filter", "select", "where", "grep", NULL},
    {"sort", "order", "arrange", NULL},
    {"reverse", "invert", "flip", NULL},
    {"copy", "clone", "duplicate", "dup", NULL},
    {"move", "rename", "mv", NULL},
    {"compare", "cmp", "diff", "equals", "eq", NULL},
    {"contains", "includes", "has", "in", NULL},
    {"empty", "blank", "nil", "null", "none", "void", NULL},
    {"split", "separate", "tokenize", "explode", NULL},
    {"concat", "combine", "merge", "implode", NULL},
    {"trim", "strip", "chomp", NULL},
    {"replace", "substitute", "sub", "swap", NULL},
    {"match", "find", "search", "regex", "regexp", NULL},

    /* Time */
    {"timestamp", "ts", "time", "datetime", NULL},
    {"duration", "elapsed", "delta", NULL},
    {"timeout", "deadline", NULL},
    {"interval", "period", NULL},
    {"millisecond", "ms", "millis", NULL},
    {"second", "sec", "s", NULL},
    {"minute", "min", "m", NULL},
    {"hour", "hr", "h", NULL},

    /* UI/Display */
    {"display", "show", "render", "draw", "paint", NULL},
    {"hide", "conceal", "invisible", NULL},
    {"visible", "shown", "displayed", NULL},
    {"button", "btn", NULL},
    {"label", "lbl", "text", NULL},
    {"image", "img", "picture", "pic", "photo", NULL},
    {"icon", "ico", NULL},
    {"window", "win", "wnd", NULL},
    {"dialog", "dlg", "modal", "popup", NULL},
    {"view", "screen", "page", NULL},
    {"component", "comp", "widget", NULL},
    {"layout", "template", "tpl", NULL},
    {"style", "css", "theme", NULL},
    {"color", "colour", "clr", NULL},
    {"width", "w", NULL},
    {"height", "h", NULL},
    {"position", "pos", "location", "loc", NULL},

    /* Events */
    {"event", "evt", "ev", "e", NULL},
    {"click", "tap", "press", NULL},
    {"hover", "mouseover", NULL},
    {"focus", "active", NULL},
    {"blur", "unfocus", "inactive", NULL},
    {"submit", "send", "post", NULL},
    {"cancel", "abort", "dismiss", NULL},
    {"select", "choose", "pick", NULL},

    {NULL}  /* Terminator */
};

/* Count of built-in groups (computed at init time) */
static int builtin_group_count = 0;

/* Local synonym groups loaded from .bore/addendum */
static char *local_groups[MAX_LOCAL_GROUPS][MAX_GROUP_SIZE];
static int local_group_count = 0;

/* Lookup table entry: word -> group info */
typedef struct {
    const char *word;
    int group_idx;      /* Index into groups */
    bool is_local;      /* true if from local addendum */
} addendum_entry_t;

static addendum_entry_t *addendum_table = NULL;
static int addendum_count = 0;

/* Comparison for qsort/bsearch */
static int entry_cmp(const void *a, const void *b)
{
    const addendum_entry_t *ea = a;
    const addendum_entry_t *eb = b;
    return strcasecmp(ea->word, eb->word);
}

/*
 * Find .bore/addendum by walking up from current directory.
 * Returns allocated path string or NULL if not found.
 */
static char *find_local_addendum(void)
{
    char cwd[BORE_MAX_PATH];
    if (!getcwd(cwd, sizeof(cwd))) {
        return NULL;
    }

    char path[BORE_MAX_PATH];
    char *dir = cwd;

    while (dir && *dir) {
        snprintf(path, sizeof(path), "%s/.bore/addendum", dir);
        if (bore_file_exists(path)) {
            return bore_strdup(path);
        }

        /* Move to parent directory */
        char *last_slash = strrchr(dir, '/');
        if (!last_slash || last_slash == dir) {
            break;
        }
        *last_slash = '\0';
    }

    return NULL;
}

/*
 * Parse a single line from addendum file into a synonym group.
 * Format: word1,word2,word3  (comma-separated, no spaces)
 * Returns number of words parsed, or 0 on error/comment.
 */
static int parse_addendum_line(const char *line, char **group, int max_words)
{
    /* Skip leading whitespace */
    while (*line && isspace((unsigned char)*line)) line++;

    /* Skip empty lines and comments */
    if (!*line || *line == '#') {
        return 0;
    }

    char *copy = bore_strdup(line);
    int count = 0;

    char *saveptr;
    char *tok = strtok_r(copy, ",", &saveptr);
    while (tok && count < max_words - 1) {
        /* Trim whitespace */
        while (*tok && isspace((unsigned char)*tok)) tok++;
        char *end = tok + strlen(tok) - 1;
        while (end > tok && isspace((unsigned char)*end)) *end-- = '\0';

        if (*tok) {
            group[count++] = bore_strdup(tok);
        }
        tok = strtok_r(NULL, ",", &saveptr);
    }

    free(copy);

    if (count > 0) {
        group[count] = NULL;  /* Terminate */
    }

    return count;
}

/*
 * Load local addendum from .bore/addendum file.
 */
static void load_local_addendum(void)
{
    char *path = find_local_addendum();
    if (!path) {
        return;
    }

    FILE *f = fopen(path, "r");
    free(path);
    if (!f) {
        return;
    }

    char line[1024];
    while (fgets(line, sizeof(line), f) && local_group_count < MAX_LOCAL_GROUPS) {
        /* Remove newline */
        size_t len = strlen(line);
        if (len > 0 && line[len-1] == '\n') {
            line[len-1] = '\0';
        }

        int count = parse_addendum_line(line, local_groups[local_group_count], MAX_GROUP_SIZE);
        if (count >= 2) {  /* Need at least 2 words for synonyms */
            local_group_count++;
        }
    }

    fclose(f);
}

/*
 * Free local addendum memory.
 */
static void free_local_addendum(void)
{
    for (int g = 0; g < local_group_count; g++) {
        for (int w = 0; local_groups[g][w]; w++) {
            free(local_groups[g][w]);
            local_groups[g][w] = NULL;
        }
    }
    local_group_count = 0;
}

int bore_addendum_init(void)
{
    if (addendum_table) return 0;  /* Already initialized */

    /* Load local addendum first */
    load_local_addendum();

    /* Count built-in groups */
    builtin_group_count = 0;
    for (int g = 0; builtin_groups[g][0]; g++) {
        builtin_group_count++;
    }

    /* Count total words */
    int total = 0;
    for (int g = 0; g < builtin_group_count; g++) {
        for (int w = 0; builtin_groups[g][w]; w++) {
            total++;
        }
    }
    for (int g = 0; g < local_group_count; g++) {
        for (int w = 0; local_groups[g][w]; w++) {
            total++;
        }
    }

    addendum_table = bore_malloc((size_t)total * sizeof(addendum_entry_t));
    addendum_count = 0;

    /* Add built-in groups to lookup table */
    for (int g = 0; g < builtin_group_count; g++) {
        for (int w = 0; builtin_groups[g][w]; w++) {
            addendum_table[addendum_count].word = builtin_groups[g][w];
            addendum_table[addendum_count].group_idx = g;
            addendum_table[addendum_count].is_local = false;
            addendum_count++;
        }
    }

    /* Add local groups to lookup table */
    for (int g = 0; g < local_group_count; g++) {
        for (int w = 0; local_groups[g][w]; w++) {
            addendum_table[addendum_count].word = local_groups[g][w];
            addendum_table[addendum_count].group_idx = g;
            addendum_table[addendum_count].is_local = true;
            addendum_count++;
        }
    }

    /* Sort for binary search */
    qsort(addendum_table, (size_t)addendum_count, sizeof(addendum_entry_t), entry_cmp);

    return 0;
}

void bore_addendum_cleanup(void)
{
    free(addendum_table);
    addendum_table = NULL;
    addendum_count = 0;

    free_local_addendum();
    builtin_group_count = 0;
}

int bore_addendum_lookup(const char *term, const char **synonyms, int max)
{
    if (!addendum_table || !term || !synonyms || max <= 0)
        return 0;

    /* Binary search for the term */
    addendum_entry_t key = {.word = term, .group_idx = 0, .is_local = false};
    const addendum_entry_t *found = bsearch(&key, addendum_table, (size_t)addendum_count,
                                             sizeof(addendum_entry_t), entry_cmp);
    if (!found)
        return 0;

    /* Return all other words in the same group */
    int count = 0;
    if (found->is_local) {
        char **group = local_groups[found->group_idx];
        for (int i = 0; group[i] && count < max; i++) {
            if (strcasecmp(group[i], term) != 0) {
                synonyms[count++] = group[i];
            }
        }
    } else {
        const char **group = builtin_groups[found->group_idx];
        for (int i = 0; group[i] && count < max; i++) {
            if (strcasecmp(group[i], term) != 0) {
                synonyms[count++] = group[i];
            }
        }
    }

    return count;
}
