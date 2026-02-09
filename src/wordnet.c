/*
 * wordnet.c - Embedded WordNet lookup for bore
 *
 * This provides a minimal subset of WordNet focusing on:
 * - Common verbs used in programming
 * - Common nouns relevant to code
 *
 * The data is embedded directly to avoid external dependencies.
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/*
 * WordNet synsets - groups of synonymous words.
 * Focus on verbs and nouns common in programming contexts.
 *
 * Format: Each array is a synset (set of synonyms).
 */
static const char *wordnet_synsets[][12] = {
    /* Verbs - Communication/Transfer */
    {"send", "transmit", "dispatch", "forward", NULL},
    {"receive", "accept", "get", "obtain", NULL},
    {"fetch", "get", "retrieve", "bring", "obtain", NULL},
    {"deliver", "hand", "pass", "give", NULL},
    {"return", "give back", "restore", NULL},

    /* Verbs - Creation/Destruction */
    {"create", "make", "produce", "generate", "form", NULL},
    {"build", "construct", "assemble", "erect", NULL},
    {"destroy", "demolish", "annihilate", "eliminate", NULL},
    {"remove", "take away", "eliminate", "get rid of", NULL},
    {"clear", "clean", "empty", "void", NULL},

    /* Verbs - Modification */
    {"change", "alter", "modify", "transform", NULL},
    {"update", "refresh", "renew", "revise", NULL},
    {"replace", "substitute", "swap", "exchange", NULL},
    {"convert", "transform", "translate", NULL},
    {"adjust", "adapt", "modify", "tune", NULL},
    {"fix", "repair", "mend", "correct", NULL},

    /* Verbs - Searching/Finding */
    {"find", "discover", "locate", "detect", NULL},
    {"search", "seek", "look for", "hunt", NULL},
    {"locate", "find", "pinpoint", "identify", NULL},
    {"detect", "discover", "find", "notice", NULL},
    {"identify", "recognize", "distinguish", NULL},

    /* Verbs - Checking/Verification */
    {"check", "verify", "examine", "inspect", NULL},
    {"test", "try", "examine", "evaluate", NULL},
    {"validate", "confirm", "verify", "authenticate", NULL},
    {"compare", "contrast", "match", NULL},
    {"ensure", "guarantee", "assure", NULL},

    /* Verbs - Control/Management */
    {"start", "begin", "commence", "initiate", NULL},
    {"stop", "halt", "cease", "terminate", NULL},
    {"continue", "proceed", "go on", "carry on", NULL},
    {"pause", "suspend", "halt", "freeze", NULL},
    {"resume", "restart", "continue", NULL},
    {"wait", "pause", "delay", NULL},
    {"run", "execute", "perform", "carry out", NULL},
    {"finish", "complete", "end", "conclude", NULL},

    /* Verbs - Organization */
    {"sort", "arrange", "order", "organize", NULL},
    {"group", "cluster", "categorize", "classify", NULL},
    {"split", "divide", "separate", "partition", NULL},
    {"merge", "combine", "unite", "join", NULL},
    {"filter", "screen", "sift", "select", NULL},

    /* Verbs - Movement/Navigation */
    {"move", "shift", "transfer", "relocate", NULL},
    {"jump", "skip", "leap", "hop", NULL},
    {"navigate", "browse", "traverse", "explore", NULL},
    {"follow", "pursue", "track", "trace", NULL},

    /* Verbs - Sizing */
    {"grow", "expand", "increase", "enlarge", NULL},
    {"shrink", "reduce", "decrease", "contract", NULL},
    {"extend", "expand", "stretch", "prolong", NULL},
    {"truncate", "shorten", "cut", "trim", NULL},

    /* Verbs - Input/Output */
    {"read", "scan", "peruse", "examine", NULL},
    {"write", "record", "inscribe", "put down", NULL},
    {"print", "output", "display", "show", NULL},
    {"display", "show", "exhibit", "present", NULL},
    {"hide", "conceal", "obscure", "mask", NULL},

    /* Verbs - Logical */
    {"include", "contain", "comprise", "encompass", NULL},
    {"exclude", "omit", "leave out", "reject", NULL},
    {"allow", "permit", "enable", "authorize", NULL},
    {"deny", "refuse", "reject", "disallow", NULL},
    {"require", "need", "demand", "necessitate", NULL},

    /* Verbs - Processing */
    {"process", "handle", "deal with", "manage", NULL},
    {"parse", "analyze", "interpret", "decode", NULL},
    {"compute", "calculate", "determine", "figure", NULL},
    {"evaluate", "assess", "judge", "appraise", NULL},
    {"resolve", "solve", "settle", "determine", NULL},

    /* Verbs - Connection */
    {"connect", "link", "join", "attach", NULL},
    {"disconnect", "detach", "separate", "unlink", NULL},
    {"bind", "tie", "attach", "fasten", NULL},
    {"unbind", "untie", "release", "detach", NULL},

    /* Verbs - Copying */
    {"copy", "duplicate", "replicate", "clone", NULL},
    {"backup", "save", "archive", "preserve", NULL},
    {"restore", "recover", "retrieve", "reclaim", NULL},

    /* Nouns - Containers */
    {"container", "holder", "vessel", "receptacle", NULL},
    {"collection", "set", "group", "assembly", NULL},
    {"list", "catalog", "inventory", "register", NULL},
    {"queue", "line", "sequence", NULL},
    {"stack", "pile", "heap", NULL},

    /* Nouns - Data */
    {"data", "information", "facts", NULL},
    {"record", "entry", "item", "row", NULL},
    {"field", "attribute", "property", "column", NULL},
    {"value", "amount", "quantity", "magnitude", NULL},
    {"result", "outcome", "output", "product", NULL},

    /* Nouns - Errors */
    {"error", "mistake", "fault", "bug", NULL},
    {"exception", "anomaly", "irregularity", NULL},
    {"failure", "breakdown", "malfunction", NULL},
    {"problem", "issue", "difficulty", "trouble", NULL},
    {"warning", "alert", "caution", "notice", NULL},

    /* Nouns - Status */
    {"status", "state", "condition", "situation", NULL},
    {"mode", "state", "condition", "setting", NULL},
    {"phase", "stage", "step", "period", NULL},

    /* Nouns - People */
    {"user", "operator", "customer", "client", NULL},
    {"admin", "administrator", "manager", "supervisor", NULL},
    {"owner", "proprietor", "holder", NULL},

    /* Nouns - Actions */
    {"action", "operation", "task", "activity", NULL},
    {"event", "occurrence", "incident", "happening", NULL},
    {"request", "petition", "appeal", "query", NULL},
    {"response", "reply", "answer", "reaction", NULL},
    {"command", "instruction", "order", "directive", NULL},

    /* Nouns - Time */
    {"time", "moment", "instant", "point", NULL},
    {"duration", "period", "span", "length", NULL},
    {"interval", "gap", "pause", "break", NULL},
    {"deadline", "limit", "cutoff", NULL},

    /* Nouns - Location */
    {"location", "position", "place", "site", NULL},
    {"path", "route", "way", "course", NULL},
    {"source", "origin", "root", "beginning", NULL},
    {"destination", "target", "goal", "end", NULL},

    /* Nouns - Document/Message */
    {"message", "communication", "note", "memo", NULL},
    {"document", "file", "record", "paper", NULL},
    {"text", "content", "body", "matter", NULL},
    {"name", "title", "designation", "label", NULL},

    /* Nouns - Boundary/Limit */
    {"limit", "boundary", "bound", "restriction", NULL},
    {"range", "scope", "extent", "span", NULL},
    {"size", "dimension", "magnitude", "extent", NULL},

    /* Adjectives */
    {"valid", "legitimate", "proper", "correct", NULL},
    {"invalid", "illegitimate", "improper", "incorrect", NULL},
    {"empty", "vacant", "void", "blank", NULL},
    {"full", "complete", "entire", "whole", NULL},
    {"active", "running", "operational", "live", NULL},
    {"inactive", "idle", "dormant", "stopped", NULL},
    {"available", "accessible", "obtainable", "ready", NULL},
    {"unavailable", "inaccessible", "unreachable", NULL},
    {"required", "mandatory", "necessary", "essential", NULL},
    {"optional", "elective", "voluntary", "discretionary", NULL},
    {"temporary", "transient", "ephemeral", "short-lived", NULL},
    {"permanent", "lasting", "enduring", "persistent", NULL},
    {"public", "open", "accessible", "visible", NULL},
    {"private", "hidden", "secret", "internal", NULL},
    {"local", "regional", "nearby", NULL},
    {"remote", "distant", "far", NULL},
    {"old", "previous", "former", "prior", NULL},
    {"new", "recent", "current", "latest", NULL},
    {"first", "initial", "primary", "beginning", NULL},
    {"last", "final", "ultimate", "ending", NULL},

    {NULL}  /* Terminator */
};

/* Lookup table: word -> synset indices (a word can be in multiple synsets) */
typedef struct {
    const char *word;
    int synset_indices[8];  /* Up to 8 synsets per word */
    int synset_count;
} wordnet_entry_t;

static wordnet_entry_t *wordnet_table = NULL;
static int wordnet_count = 0;

/* Comparison for qsort/bsearch */
static int entry_cmp(const void *a, const void *b)
{
    const wordnet_entry_t *ea = a;
    const wordnet_entry_t *eb = b;
    return strcasecmp(ea->word, eb->word);
}

int bore_wordnet_init(void)
{
    if (wordnet_table) return 0;  /* Already initialized */

    /* First pass: count unique words */
    /* Use a simple linear approach for now */
    const char *all_words[4096];
    int all_count = 0;

    for (int s = 0; wordnet_synsets[s][0]; s++) {
        for (int w = 0; wordnet_synsets[s][w]; w++) {
            const char *word = wordnet_synsets[s][w];
            /* Skip multi-word phrases */
            if (strchr(word, ' ')) continue;

            /* Check if already seen */
            bool found = false;
            for (int i = 0; i < all_count; i++) {
                if (strcasecmp(all_words[i], word) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found && all_count < 4096) {
                all_words[all_count++] = word;
            }
        }
    }

    /* Allocate lookup table */
    wordnet_table = bore_calloc((size_t)all_count, sizeof(wordnet_entry_t));
    wordnet_count = all_count;

    /* Initialize entries */
    for (int i = 0; i < all_count; i++) {
        wordnet_table[i].word = all_words[i];
        wordnet_table[i].synset_count = 0;
    }

    /* Second pass: map words to synsets */
    for (int s = 0; wordnet_synsets[s][0]; s++) {
        for (int w = 0; wordnet_synsets[s][w]; w++) {
            const char *word = wordnet_synsets[s][w];
            if (strchr(word, ' ')) continue;

            /* Find entry and add synset index */
            for (int i = 0; i < wordnet_count; i++) {
                if (strcasecmp(wordnet_table[i].word, word) == 0) {
                    if (wordnet_table[i].synset_count < 8) {
                        wordnet_table[i].synset_indices[wordnet_table[i].synset_count++] = s;
                    }
                    break;
                }
            }
        }
    }

    /* Sort for binary search */
    qsort(wordnet_table, (size_t)wordnet_count, sizeof(wordnet_entry_t), entry_cmp);

    return 0;
}

void bore_wordnet_cleanup(void)
{
    free(wordnet_table);
    wordnet_table = NULL;
    wordnet_count = 0;
}

int bore_wordnet_lookup(const char *term, const char **synonyms, int max)
{
    if (!wordnet_table || !term || !synonyms || max <= 0)
        return 0;

    /* Skip multi-word terms */
    if (strchr(term, ' '))
        return 0;

    /* Binary search for the term */
    wordnet_entry_t key = {.word = term, .synset_count = 0, .synset_indices = {0}};
    wordnet_entry_t *found = bsearch(&key, wordnet_table, (size_t)wordnet_count,
                                      sizeof(wordnet_entry_t), entry_cmp);
    if (!found)
        return 0;

    /* Collect synonyms from all synsets this word belongs to */
    int count = 0;

    for (int s = 0; s < found->synset_count && count < max; s++) {
        const char **synset = wordnet_synsets[found->synset_indices[s]];

        for (int w = 0; synset[w] && count < max; w++) {
            const char *word = synset[w];

            /* Skip multi-word phrases */
            if (strchr(word, ' ')) continue;

            /* Don't include the search term itself */
            if (strcasecmp(word, term) == 0) continue;

            /* Don't add duplicates */
            bool dup = false;
            for (int i = 0; i < count; i++) {
                if (strcasecmp(synonyms[i], word) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                synonyms[count++] = word;
            }
        }
    }

    return count;
}
