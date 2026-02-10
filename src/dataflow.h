/*
 * dataflow.h - Intra-procedural data flow analysis for bore
 *
 * Provides analysis of how data flows within functions:
 * - Assignment chains: where does a value come from
 * - Taint tracking: does external input reach output
 */

#ifndef BORE_DATAFLOW_H
#define BORE_DATAFLOW_H

#include <stdbool.h>
#include <stdio.h>
#include "patterns.h"

/* Source types for data flow */
typedef enum {
    BORE_SOURCE_UNKNOWN = 0,
    BORE_SOURCE_LITERAL,      /* Constant value */
    BORE_SOURCE_PARAMETER,    /* Function parameter */
    BORE_SOURCE_LOCAL,        /* Local variable */
    BORE_SOURCE_GLOBAL,       /* Global variable */
    BORE_SOURCE_CALL_RETURN,  /* Function call return */
    BORE_SOURCE_FIELD,        /* Struct/object field */
    BORE_SOURCE_INDEX,        /* Array/map index */
    BORE_SOURCE_EXTERNAL,     /* External input (file, network, etc.) */
    BORE_SOURCE_COUNT
} bore_source_type_t;

/* Data flow location */
typedef struct {
    char *file_path;
    int line;
    int col;
    char *var_name;
    bore_source_type_t source_type;
} bore_flow_loc_t;

/* Data flow chain (linked list of locations) */
typedef struct bore_flow_chain {
    bore_flow_loc_t loc;
    struct bore_flow_chain *prev;  /* Where the data came from */
    struct bore_flow_chain *next;  /* For list traversal */
} bore_flow_chain_t;

/* Data flow analysis result */
typedef struct {
    char *target_var;           /* Variable we're analyzing */
    bore_flow_chain_t *sources; /* List of data sources */
    int source_count;
    bool tainted;               /* Does it come from external input? */
} bore_flow_result_t;

/* Taint path (for --taint output) */
typedef struct bore_taint_path {
    char *source_desc;          /* Description of the source (e.g., "user input") */
    bore_flow_loc_t source_loc;
    char *sink_desc;            /* Description of the sink (e.g., "SQL query") */
    bore_flow_loc_t sink_loc;
    bore_flow_chain_t *path;    /* Path from source to sink */
    struct bore_taint_path *next;
} bore_taint_path_t;

/* ============================================================================
 * Data Flow Analysis API
 * ============================================================================ */

/*
 * Analyze where a variable's value comes from.
 * @param file_path File containing the variable
 * @param line Line number
 * @param var_name Variable name (or NULL to analyze at position)
 * @return Flow result (caller must free with bore_flow_free_result)
 */
bore_flow_result_t *bore_flow_analyze_from(const char *file_path, int line,
                                            const char *var_name);

/*
 * Analyze where a variable's value goes to.
 * @param file_path File containing the variable
 * @param line Line number
 * @param var_name Variable name
 * @return Flow result showing usages
 */
bore_flow_result_t *bore_flow_analyze_to(const char *file_path, int line,
                                          const char *var_name);

/*
 * Find tainted paths (external input -> sensitive operations).
 * @param path Directory or file to analyze
 * @return List of taint paths (caller must free with bore_flow_free_taint)
 */
bore_taint_path_t *bore_flow_find_taint(const char *path);

/* ============================================================================
 * Cleanup
 * ============================================================================ */

/* Free flow result */
void bore_flow_free_result(bore_flow_result_t *result);

/* Free taint paths */
void bore_flow_free_taint(bore_taint_path_t *paths);

/* ============================================================================
 * Output
 * ============================================================================ */

/* Print flow result */
void bore_flow_print_result(bore_flow_result_t *result, FILE *out);

/* Print taint paths */
void bore_flow_print_taint(bore_taint_path_t *paths, FILE *out);

/* Get source type name */
const char *bore_source_type_name(bore_source_type_t type);

#endif /* BORE_DATAFLOW_H */
