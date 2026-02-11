/*
 * ts_extract.h - Tree-sitter based symbol and call graph extraction
 *
 * Provides AST-based extraction of symbols, function calls, and imports
 * using tree-sitter parsers for accurate analysis.
 */

#ifndef BORE_TS_EXTRACT_H
#define BORE_TS_EXTRACT_H

#include "symbols.h"
#include "patterns.h"
#include <stdbool.h>

/*
 * Initialize tree-sitter extraction subsystem.
 * Must be called before any other ts_extract functions.
 * Returns 0 on success, -1 on failure.
 */
int bore_ts_init(void);

/*
 * Cleanup tree-sitter extraction subsystem.
 * Frees all allocated parsers and query resources.
 */
void bore_ts_cleanup(void);

/*
 * Check if tree-sitter extraction is available for a language.
 * Returns true if a grammar is available, false otherwise.
 */
bool bore_ts_supported(bore_lang_t lang);

/*
 * Extract symbols, calls, and imports from a file using tree-sitter.
 *
 * Parameters:
 *   path - Path to the source file
 *   idx  - Symbol index to populate
 *
 * Returns 0 on success, -1 on failure.
 * On failure, caller should fall back to heuristic extraction.
 */
int bore_ts_extract_symbols(const char *path, bore_symbol_index_t *idx);

#endif /* BORE_TS_EXTRACT_H */
