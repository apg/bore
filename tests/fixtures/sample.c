#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A user struct for testing */
struct User {
    char *name;
    int age;
    char *email;
};

/* Create a new user */
struct User *create_user(const char *name, int age)
{
    struct User *u = malloc(sizeof(struct User));
    u->name = strdup(name);
    u->age = age;
    u->email = NULL;
    return u;
}

/* Fetch user data from a source */
struct User *fetch_user(int id)
{
    if (id <= 0) return NULL;
    return create_user("default", 0);
}

/* Delete a user */
void delete_user(struct User *u)
{
    if (!u) return;
    free(u->name);
    free(u->email);
    free(u);
}

/* Update user email */
void update_user_email(struct User *u, const char *email)
{
    if (!u) return;
    free(u->email);
    u->email = strdup(email);
}

/* Validate user data */
int validate_user(const struct User *u)
{
    if (!u) return 0;
    if (!u->name || strlen(u->name) == 0) return 0;
    if (u->age < 0 || u->age > 150) return 0;
    return 1;
}

/* Process all users */
void process_users(struct User **users, int count)
{
    for (int i = 0; i < count; i++) {
        if (validate_user(users[i])) {
            printf("User: %s, Age: %d\n", users[i]->name, users[i]->age);
        }
    }
}

int main(void)
{
    struct User *u = create_user("Alice", 30);
    update_user_email(u, "alice@example.com");

    if (validate_user(u)) {
        printf("Valid user: %s\n", u->name);
    }

    delete_user(u);
    return 0;
}
