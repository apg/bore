#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Taint source: reads user input */
char *read_user_input(void)
{
    char *buf = malloc(1024);
    if (!buf) return NULL;
    if (fgets(buf, 1024, stdin) == NULL) {
        free(buf);
        return NULL;
    }
    return buf;
}

/* Taint sink: executes a system command */
void execute_command(const char *cmd)
{
    system(cmd);
}

/* Taint sink: writes to SQL query */
void run_query(const char *query)
{
    printf("SQL: %s\n", query);
}

/* Taint propagation: input flows to command */
void process_input(void)
{
    char *input = read_user_input();
    if (!input) return;

    char cmd[2048];
    snprintf(cmd, sizeof(cmd), "echo %s", input);
    execute_command(cmd);

    free(input);
}

/* Another taint path: input flows to SQL */
void handle_request(void)
{
    char *name = read_user_input();
    if (!name) return;

    char query[2048];
    snprintf(query, sizeof(query), "SELECT * FROM users WHERE name='%s'", name);
    run_query(query);

    free(name);
}

int main(void)
{
    process_input();
    handle_request();
    return 0;
}
