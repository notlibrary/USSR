#include "ussr.h"

#include <stdio.h>

#ifndef _WIN32
extern int fileno(FILE *stream);
#endif
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#include "prng64_xrp32.h"
#include <math.h>
#include <errno.h>

#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#include <sys/types.h>
#include <sys/stat.h>
#else
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#endif

#ifndef _WIN32
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#endif
#ifdef _WIN32
#include <io.h>
#endif

#include "uthash.h"
#include "uno.h"
#include "gc.h"
#include "ussr_oop_builtins.h"
#include "process.h"

int yylex(void);
int yyparse(void);
void yyerror(const char *message);

extern int yylineno;
extern char *yytext;
extern FILE *yyin;

typedef struct yy_buffer_state *YY_BUFFER_STATE;

extern YY_BUFFER_STATE yy_scan_string(const char *str);
extern void yy_delete_buffer(YY_BUFFER_STATE buffer);

extern ussr_command_list_t *ussr_parsed_program;

static char *ussr_strdup(const char *src);

/* Parse-location state: see ussr_parse_begin() in ussr.h. */
static const char *ussr_parse_name = "<input>";
static ussr_line_lookup_t ussr_parse_lookup = NULL;
static const void *ussr_parse_context = NULL;

char ussr_missing_command[128] = "";

const char *ussr_source_name_intern(const char *name)
{
    /* A short list: one entry per distinct file name ever parsed. */
    static char **names = NULL;
    static size_t count = 0;
    char **grown;
    size_t i;

    if (name == NULL)
        return NULL;

    for (i = 0; i < count; ++i)
        if (strcmp(names[i], name) == 0)
            return names[i];

    grown = realloc(names, (count + 1) * sizeof(*grown));
    if (grown == NULL)
        return NULL;
    names = grown;
    names[count] = ussr_strdup(name);
    if (names[count] == NULL)
        return NULL;

    return names[count++];
}

void ussr_parse_begin(
    const char *name,
    ussr_line_lookup_t lookup,
    const void *context
)
{
    const char *interned = ussr_source_name_intern(
        name != NULL ? name : "<input>");

    ussr_parse_name = interned != NULL ? interned : "<input>";
    ussr_parse_lookup = lookup;
    ussr_parse_context = context;
    yylineno = 1;
}

void ussr_parse_end(void)
{
    ussr_parse_lookup = NULL;
    ussr_parse_context = NULL;
}

void ussr_parse_locate(int text_line, const char **file, int *line)
{
    const char *found_file = NULL;
    int found_line = text_line;

    if (ussr_parse_lookup == NULL ||
        ussr_parse_lookup(
            ussr_parse_context, text_line, &found_file, &found_line) != 0 ||
        found_file == NULL)
    {
        found_file = ussr_parse_name;
        found_line = text_line;
    }
    else
    {
        found_file = ussr_source_name_intern(found_file);
        if (found_file == NULL)
            found_file = ussr_parse_name;
    }

    if (file != NULL)
        *file = found_file;
    if (line != NULL)
        *line = found_line;
}
static ussr_definition_t *ussr_find_definition(const char *name);
int ussr_argument_evaluate(
    const ussr_argument_t *argument,
    ussr_value_t *result
);
static int ussr_remove_variable(const char *name);

static int ussr_execute_external_io(
    const char *command,
    const ussr_value_t *values,
    size_t value_count,
    const char *input,
    char **output,
    ussr_value_t *result
);

static int ussr_execute_advanced_control(
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
);

void ussr_expression_free(ussr_expression_t *expression);


static int ussr_remove_variable(const char *name);

typedef enum
{
    USSR_EXEC_OK = 0,
    USSR_EXEC_ERROR = -1,
    USSR_EXEC_BREAK = 1,
    USSR_EXEC_CONTINUE = 2,
    USSR_EXEC_RETURN = 3
} ussr_exec_status_t;

#define USSR_MAX_LOOP_ITERATIONS 1000000UL

/* Local variables are kept in their own linear store, one per scope. */
typedef ussr_scope_variable_t ussr_local_variable_t;

typedef struct ussr_hash_entry_t
{
    char *name;
    ussr_value_t value;
    UT_hash_handle hh;
} ussr_hash_entry_t;

/* Default global scope used at the top level and whenever the
 * scheduler has not installed a process scope. */
static ussr_scope_t ussr_default_scope;
static ussr_scope_t *ussr_current_scope_ptr = NULL;

/* Explicit !/? variables live in a separate uthash table.  The table
 * is global on purpose: scheduled processes share it as an IPC
 * channel, like shared memory between kernel threads. */
static ussr_hash_entry_t *map = NULL;
static ussr_definition_t *definitions = NULL;

/*
 * Fast inverse square root, based on the classic Quake III algorithm.
 *
 * USSR REAL is double, while the original algorithm operates on
 * IEEE-754 binary32 float. The argument is therefore converted to
 * float before the bit-level approximation and converted back to
 * double for the USSR result.
 */
static int
ussr_fast_inverse_sqrt(
    double number,
    double *result
)
{
    float x;
    float x2;
    float y;
    uint32_t bits;
    const float three_halfs = 1.5F;

    if (result == NULL || number <= 0.0 || !isfinite(number))
        return -1;

    x = (float)number;

    if (x <= 0.0F || !isfinite(x))
        return -1;

    x2 = x * 0.5F;
    y = x;

    memcpy(&bits, &y, sizeof(bits));

    bits = UINT32_C(0x5f3759df) - (bits >> 1);

    memcpy(&y, &bits, sizeof(y));

    /* First Newton-Raphson iteration. */
    y = y * (three_halfs - (x2 * y * y));

    *result = (double)y;

    return 0;
}

static ussr_scope_t *ussr_active_scope(void)
{
    return ussr_current_scope_ptr != NULL
        ? ussr_current_scope_ptr
        : &ussr_default_scope;
}

ussr_scope_t *ussr_scope_create(void)
{
    return calloc(1, sizeof(ussr_scope_t));
}

static void ussr_scope_index_drop(ussr_scope_t *scope);

static void ussr_vars_free(ussr_scope_variable_t *vars, size_t count)
{
    size_t i;

    for (i = 0; i < count; ++i)
    {
        free(vars[i].name);
        ussr_value_free(&vars[i].value);
    }

    free(vars);
}

/* Drops a call's values; its slot arrays stay for the next call. */
static void ussr_locals_clear(ussr_locals_t *locals)
{
    size_t i;

    for (i = 0; i < locals->name_count; ++i)
    {
        if (locals->assigned[i])
        {
            ussr_value_free(&locals->values[i]);
            locals->assigned[i] = 0;
        }
    }

    locals->names = NULL;
    locals->name_count = 0;
}

void ussr_locals_reset(ussr_scope_t *scope)
{
    if (scope == NULL)
        scope = &ussr_default_scope;

    while (scope->local_depth > 0)
        ussr_locals_clear(&scope->locals[--scope->local_depth]);
}

static void ussr_locals_free_all(ussr_scope_t *scope)
{
    size_t i;

    ussr_locals_reset(scope);

    for (i = 0; i < scope->local_capacity; ++i)
    {
        free(scope->locals[i].values);
        free(scope->locals[i].assigned);
    }

    free(scope->locals);
    scope->locals = NULL;
    scope->local_capacity = 0;
}

void ussr_scope_free(ussr_scope_t *scope)
{
    if (scope == NULL)
        return;

    ussr_locals_free_all(scope);
    ussr_vars_free(scope->vars, scope->count);
    ussr_scope_index_drop(scope);
    free(scope);
}

int ussr_locals_push(char *const *names, size_t name_count)
{
    ussr_scope_t *scope = ussr_active_scope();
    ussr_locals_t *top;

    if (scope->local_depth == scope->local_capacity)
    {
        size_t capacity = scope->local_capacity == 0
            ? 16 : scope->local_capacity * 2;
        ussr_locals_t *grown = realloc(
            scope->locals, capacity * sizeof(*grown));

        if (grown == NULL)
            return -1;

        memset(grown + scope->local_capacity, 0,
               (capacity - scope->local_capacity) * sizeof(*grown));
        scope->locals = grown;
        scope->local_capacity = capacity;
    }

    top = &scope->locals[scope->local_depth];

    if (top->capacity < name_count)
    {
        ussr_value_t *values = realloc(
            top->values, name_count * sizeof(*values));
        unsigned char *assigned;

        if (values == NULL)
            return -1;
        top->values = values;

        assigned = realloc(top->assigned, name_count);
        if (assigned == NULL)
            return -1;
        top->assigned = assigned;
        top->capacity = name_count;
    }

    if (name_count > 0)
        memset(top->assigned, 0, name_count);
    top->names = names;
    top->name_count = name_count;
    ++scope->local_depth;

    return 0;
}

void ussr_locals_pop(void)
{
    ussr_scope_t *scope = ussr_active_scope();

    if (scope->local_depth > 0)
        ussr_locals_clear(&scope->locals[--scope->local_depth]);
}

size_t ussr_locals_depth(void)
{
    return ussr_active_scope()->local_depth;
}

/* The innermost call's locals if `name` is local there (and its slot),
 * else NULL. */
static ussr_locals_t *ussr_locals_for(const char *name, size_t *slot)
{
    ussr_scope_t *scope = ussr_active_scope();
    ussr_locals_t *top;
    size_t i;

    if (scope->local_depth == 0)
        return NULL;

    top = &scope->locals[scope->local_depth - 1];

    for (i = 0; i < top->name_count; ++i)
    {
        if (strcmp(top->names[i], name) == 0)
        {
            *slot = i;
            return top;
        }
    }

    return NULL;
}

static int ussr_locals_store(
    ussr_locals_t *locals,
    size_t slot,
    const ussr_value_t *value
)
{
    ussr_value_t copy = ussr_value_copy(value);

    if (locals->assigned[slot])
        ussr_value_free(&locals->values[slot]);
    locals->values[slot] = copy;
    locals->assigned[slot] = 1;

    return 0;
}

void ussr_scope_set_current(ussr_scope_t *scope)
{
    ussr_current_scope_ptr = scope;
}

ussr_scope_t *ussr_scope_current(void)
{
    return ussr_active_scope();
}

ussr_expression_t *
ussr_make_binary_expression(
    ussr_expression_t *left,
    ussr_operator_t operator,
    ussr_expression_t *right
)
{
    ussr_expression_t *expression;

    expression = malloc(sizeof(*expression));
    if (expression == NULL)
    {
        ussr_expression_free(left);
        ussr_expression_free(right);
        return NULL;
    }

    expression->type = USSR_EXPR_BINARY;
    expression->data.binary.left = left;
    expression->data.binary.operator = operator;
    expression->data.binary.right = right;

    return expression;
}

int
ussr_execute_user_definition(
    const char *name,
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    ussr_definition_t *definition;
    ussr_saved_variable_t *saved;
    ussr_value_t *values;
    ussr_value_t result;
    const ussr_value_t *return_value;
    size_t i;
    int execute_result;

    definition = ussr_find_definition(name);

    if (definition == NULL)
        return -1;

    if (argument_count != definition->parameter_count)
    {
        fprintf(
            stderr,
            "USSR: %s expects %zu parameter%s\n",
            name,
            definition->parameter_count,
            definition->parameter_count == 1 ? "" : "s"
        );
        return -1;
    }

    saved = calloc(
        definition->parameter_count + 1,
        sizeof(*saved)
    );

    values = calloc(
        definition->parameter_count,
        sizeof(*values)
    );

    if (saved == NULL ||
        (definition->parameter_count != 0 && values == NULL))
    {
        free(saved);
        free(values);
        return -1;
    }

    /*
     * Evaluate arguments before modifying the caller's map.
     */
    for (i = 0; i < definition->parameter_count; ++i)
    {
        if (ussr_argument_evaluate(
                &arguments[i],
                &values[i]) != 0)
        {
            while (i > 0)
            {
                --i;
                ussr_value_free(&values[i]);
            }

            free(values);
            free(saved);

            return -1;
        }
    }

    /*
     * Save parameter map and the definition's return variable.
     */
    for (i = 0; i < definition->parameter_count; ++i)
    {
        const ussr_value_t *old;

        saved[i].name =
            ussr_strdup(definition->parameter_names[i]);

        old = ussr_get_variable(
            definition->parameter_names[i]
        );

        if (old != NULL)
        {
            saved[i].existed = 1;
            saved[i].value = ussr_value_copy(old);
        }
    }

    saved[definition->parameter_count].name =
        ussr_strdup(definition->return_name);

    return_value =
        ussr_get_variable(definition->return_name);

    if (return_value != NULL)
    {
        saved[definition->parameter_count].existed = 1;
        saved[definition->parameter_count].value =
            ussr_value_copy(return_value);
    }

    /*
     * Bind parameters.
     */
    for (i = 0; i < definition->parameter_count; ++i)
    {
        if (ussr_set_variable(
                definition->parameter_names[i],
                &values[i]) != 0)
        {
            execute_result = -1;
            goto restore;
        }
    }

    /*
     * Execute the definition body.
     */
    execute_result =
        ussr_execute_program(definition->body);

    if (execute_result == USSR_EXEC_RETURN)
    {
        return_value =
            ussr_get_variable(definition->return_name);

        if (return_value == NULL)
            result = ussr_null();
        else
            result = ussr_value_copy(return_value);

        execute_result = USSR_EXEC_OK;
        goto restore;
    }

    if (execute_result != USSR_EXEC_OK)
        goto restore;

    /*
     * Get the definition's return value.
     */
    return_value =
        ussr_get_variable(definition->return_name);

    if (return_value == NULL)
        result = ussr_null();
    else
        result = ussr_value_copy(return_value);

restore:

    /*
     * Restore the caller's map.
     */
    for (i = definition->parameter_count + 1; i > 0; --i)
    {
        size_t index = i - 1;

        if (saved[index].name == NULL)
            continue;

        if (saved[index].existed)
        {
            ussr_set_variable(
                saved[index].name,
                &saved[index].value
            );
        }
        else
        {
            /*
             * Variables created only inside the definition are
             * removed during restoration below.
             */
        }
    }

    /*
     * Remove variables created only inside the definition.
     */
    for (i = 0; i < definition->parameter_count + 1; ++i)
    {
        if (!saved[i].existed)
            ussr_remove_variable(saved[i].name);
    }

    for (i = 0; i < definition->parameter_count; ++i)
        ussr_value_free(&values[i]);

    free(values);

    for (i = 0; i < definition->parameter_count + 1; ++i)
    {
        free(saved[i].name);
        ussr_value_free(&saved[i].value);
    }

    free(saved);

    if (execute_result != USSR_EXEC_OK)
        return execute_result;

    /*
     * The definition's return value becomes the caller's
     * return variable.
     */
    if (ussr_set_variable(return_name, &result) != 0)
    {
        ussr_value_free(&result);
        return -1;
    }

    ussr_value_free(&result);

    return 0;
}

static int
ussr_command_is_definition(const ussr_command_t *command)
{
    if (command == NULL || command->argument_count == 0)
        return 0;

    if (command->arguments[
            command->argument_count - 1
        ].type != USSR_ARGUMENT_COMMAND_LIST)
        return 0;

    if (strcmp(command->name, "@") == 0 ||
        strcmp(command->name, "if") == 0 ||
        strcmp(command->name, "elif") == 0 ||
        strcmp(command->name, "else") == 0 ||
        strcmp(command->name, "while") == 0 ||
        strcmp(command->name, "break") == 0 ||
        strcmp(command->name, "continue") == 0 ||
        strcmp(command->name, "return") == 0)
        return 0;

    return 1;
}

static ussr_definition_t *
ussr_find_definition(const char *name)
{
    ussr_definition_t *definition;

    if (name == NULL)
        return NULL;

    definition = definitions;

    while (definition != NULL)
    {
        if (strcmp(definition->name, name) == 0)
            return definition;

        definition = definition->next;
    }

    return NULL;
}

int
ussr_is_user_definition(const char *name)
{
    return ussr_find_definition(name) != NULL;
}

int
ussr_define_command(
    const char *name,
    const char *return_name,
    char **parameter_names,
    size_t parameter_count,
    ussr_command_list_t *body
)
{
    ussr_definition_t *definition;
    size_t i;

    if (name == NULL ||
        return_name == NULL ||
        body == NULL)
        return -1;

    if (ussr_find_definition(name) != NULL)
    {
        fprintf(
            stderr,
            "USSR: definition '%s' already exists\n",
            name
        );
        return -1;
    }

    definition = calloc(1, sizeof(*definition));

    if (definition == NULL)
        return -1;

    definition->name = ussr_strdup(name);
    definition->return_name = ussr_strdup(return_name);
    definition->parameter_count = parameter_count;
    definition->body = body;

    if (definition->name == NULL ||
        definition->return_name == NULL)
    {
        free(definition->name);
        free(definition->return_name);
        free(definition);
        return -1;
    }

    if (parameter_count != 0)
    {
        definition->parameter_names = calloc(
            parameter_count,
            sizeof(*definition->parameter_names)
        );

        if (definition->parameter_names == NULL)
        {
            free(definition->name);
            free(definition->return_name);
            free(definition);
            return -1;
        }

        for (i = 0; i < parameter_count; ++i)
        {
            definition->parameter_names[i] =
                ussr_strdup(parameter_names[i]);

            if (definition->parameter_names[i] == NULL)
            {
                while (i > 0)
                {
                    --i;
                    free(definition->parameter_names[i]);
                }

                free(definition->parameter_names);
                free(definition->name);
                free(definition->return_name);
                free(definition);
                return -1;
            }
        }
    }

    definition->next = definitions;
    definitions = definition;

    return 0;
}

void
ussr_definitions_cleanup(void)
{
    ussr_definition_t *definition;
    ussr_definition_t *next;
    size_t i;

    definition = definitions;

    while (definition != NULL)
    {
        next = definition->next;

        free(definition->name);
        free(definition->return_name);

        for (i = 0; i < definition->parameter_count; ++i)
            free(definition->parameter_names[i]);

        free(definition->parameter_names);

/*        ussr_command_list_free(definition->body); */

        free(definition);

        definition = next;
    }

    definitions = NULL;
}



static void ussr_fatal(const char *message)
{
    fprintf(stderr, "USSR: %s\n", message);
    exit(EXIT_FAILURE);
}

static char *ussr_strdup(const char *src)
{
    size_t length;
    char *dst;

    if (src == NULL)
        return NULL;

    length = strlen(src);

    dst = malloc(length + 1);

    if (dst == NULL)
        ussr_fatal("out of memory");

    memcpy(dst, src, length + 1);

    return dst;
}

void ussr_init(void)
{
    memset(&ussr_default_scope, 0, sizeof(ussr_default_scope));
    ussr_current_scope_ptr = NULL;
    map = NULL;
}

void ussr_cleanup(void)
{
    ussr_hash_entry_t *variable;
    ussr_hash_entry_t *tmp;
    size_t i;
    ussr_scope_t *scope = &ussr_default_scope;

    ussr_locals_free_all(scope);

    for (i = 0; i < scope->count; ++i)
    {
        free(scope->vars[i].name);
        ussr_value_free(&scope->vars[i].value);
    }

    free(scope->vars);
    ussr_scope_index_drop(scope);
    memset(&ussr_default_scope, 0, sizeof(ussr_default_scope));
    ussr_current_scope_ptr = NULL;

    HASH_ITER(hh, map, variable, tmp)
    {
        HASH_DEL(map, variable);
        free(variable->name);
        ussr_value_free(&variable->value);
        free(variable);
    }

    map = NULL;
    ussr_definitions_cleanup();
}

ussr_value_t ussr_null(void)
{
    ussr_value_t value;

    memset(&value, 0, sizeof(value));
    value.type = USSR_NULL;

    return value;
}

ussr_value_t ussr_integer(ussr_int_t integer)
{
    ussr_value_t value;

    memset(&value, 0, sizeof(value));
    value.type = USSR_INTEGER;
    value.data.integer = integer;

    return value;
}

ussr_value_t ussr_real(double real)
{
    ussr_value_t value;

    memset(&value, 0, sizeof(value));
    value.type = USSR_REAL;
    value.data.real = real;

    return value;
}

ussr_value_t ussr_boolean(int boolean)
{
    ussr_value_t value;

    memset(&value, 0, sizeof(value));
    value.type = USSR_BOOLEAN;
    value.data.boolean = boolean != 0;

    return value;
}

typedef union
{
    struct
    {
        size_t refs;
        size_t len;      /* strlen of the text, or (size_t)-1: not known yet */
    } h;
    double align;
} ussr_text_head_t;

#define USSR_TEXT_HEAD(text) ((ussr_text_head_t *)(void *)(text) - 1)

char *ussr_text_alloc(size_t len)
{
    ussr_text_head_t *head = malloc(sizeof(*head) + len + 1);

    if (head == NULL)
        return NULL;
    head->h.refs = 1;
    head->h.len = (size_t)-1; /* the caller writes the text */
    return (char *)(head + 1);
}

char *ussr_text_new(const char *text, size_t len)
{
    char *copy = ussr_text_alloc(len);

    if (copy == NULL)
        return NULL;
    memcpy(copy, text, len);
    copy[len] = '\0';
    USSR_TEXT_HEAD(copy)->h.len = strlen(copy);
    return copy;
}

char *ussr_text_dup(const char *text)
{
    return text != NULL ? ussr_text_new(text, strlen(text)) : NULL;
}

char *ussr_text_retain(char *text)
{
    if (text != NULL)
        USSR_TEXT_HEAD(text)->h.refs++;
    return text;
}

void ussr_text_release(char *text)
{
    if (text != NULL && --USSR_TEXT_HEAD(text)->h.refs == 0)
        free(USSR_TEXT_HEAD(text));
}

size_t ussr_text_length(const char *text)
{
    ussr_text_head_t *head;

    if (text == NULL)
        return 0;
    head = USSR_TEXT_HEAD((char *)text);
    if (head->h.len == (size_t)-1)
        head->h.len = strlen(text);
    return head->h.len;
}

ussr_value_t ussr_string(const char *string)
{
    ussr_value_t value;

    memset(&value, 0, sizeof(value));
    value.type = USSR_STRING;
    value.data.string = ussr_text_dup(string);

    return value;
}

void ussr_value_free(ussr_value_t *value)
{
    if (value == NULL)
        return;

    if (value->type == USSR_STRING)
        ussr_text_release(value->data.string);
    else if (value->type == USSR_VECTOR)
        ussr_vector_release(value->data.vector);
    else if (value->type == USSR_STRUCT)
        ussr_struct_instance_release(value->data.instance);
    else if (value->type == USSR_BTREE)
        ussr_btree_release(value->data.btree);

    *value = ussr_null();
}

ussr_value_t ussr_value_copy(const ussr_value_t *value)
{
    ussr_value_t copy;

    if (value == NULL)
        return ussr_null();

    copy.type = value->type;

    switch (value->type)
    {
        case USSR_NULL:
            break;

        case USSR_INTEGER:
            copy.data.integer = value->data.integer;
            break;

        case USSR_REAL:
            copy.data.real = value->data.real;
            break;

        case USSR_BOOLEAN:
            copy.data.boolean = value->data.boolean;
            break;

        case USSR_STRING:
            copy.data.string = ussr_text_retain(value->data.string);
            break;

        case USSR_VECTOR:
            ussr_vector_retain(value->data.vector);
            copy.data.vector = value->data.vector;
            break;

        case USSR_STRUCT:
            ussr_struct_instance_retain(value->data.instance);
            copy.data.instance = value->data.instance;
            break;

        case USSR_BTREE:
            ussr_btree_retain(value->data.btree);
            copy.data.btree = value->data.btree;
            break;
    }

    return copy;
}

static int ussr_vars_set(
    ussr_scope_variable_t **vars,
    size_t *count,
    size_t *capacity,
    const char *name,
    const ussr_value_t *value
)
{
    size_t i;

    for (i = 0; i < *count; ++i)
    {
        if (strcmp((*vars)[i].name, name) == 0)
        {
            ussr_value_t copy = ussr_value_copy(value);
            ussr_value_free(&(*vars)[i].value);
            (*vars)[i].value = copy;
            return 0;
        }
    }

    if (*count == *capacity)
    {
        size_t grown_capacity = *capacity == 0 ? 16 : *capacity * 2;
        ussr_scope_variable_t *new_vars;

        new_vars = realloc(*vars, grown_capacity * sizeof(*new_vars));
        if (new_vars == NULL)
            return -1;

        *vars = new_vars;
        *capacity = grown_capacity;
    }

    (*vars)[*count].name = ussr_strdup(name);
    if ((*vars)[*count].name == NULL)
        return -1;

    (*vars)[*count].value = ussr_value_copy(value);
    ++*count;

    return 0;
}

/*
 * The scope's name index: open addressing over vars positions, so a
 * global read or write does not compare against every global (programs
 * with hundreds of them paid that on each access).
 */
static size_t ussr_scope_name_hash(const char *name)
{
    size_t hash = 2166136261u;

    while (*name != '\0')
    {
        hash ^= (unsigned char)*name++;
        hash *= 16777619u;
    }
    return hash;
}

static void ussr_scope_index_drop(ussr_scope_t *scope)
{
    free(scope->index);
    scope->index = NULL;
    scope->index_size = 0;
}

static void ussr_scope_index_put(ussr_scope_t *scope, size_t position)
{
    size_t mask = scope->index_size - 1;
    size_t at = ussr_scope_name_hash(scope->vars[position].name) & mask;

    while (scope->index[at] != 0)
        at = (at + 1) & mask;
    scope->index[at] = position + 1;
}

/* Make the index cover every variable with at most half its slots used;
 * 0 when it does. On failure there is no index and lookups fall back to
 * the linear scan. */
static int ussr_scope_index_ready(ussr_scope_t *scope)
{
    size_t size;
    size_t i;

    if (scope->index != NULL && scope->count * 2 < scope->index_size)
        return 0;

    size = scope->index_size == 0 ? 64 : scope->index_size;
    while (scope->count * 2 >= size)
        size *= 2;

    ussr_scope_index_drop(scope);
    scope->index = calloc(size, sizeof(*scope->index));
    if (scope->index == NULL)
        return -1;
    scope->index_size = size;
    for (i = 0; i < scope->count; ++i)
        ussr_scope_index_put(scope, i);
    return 0;
}

/* name's position in scope->vars, or (size_t)-1 */
static size_t ussr_scope_position(ussr_scope_t *scope, const char *name)
{
    size_t i;

    if (ussr_scope_index_ready(scope) == 0)
    {
        size_t mask = scope->index_size - 1;
        size_t at = ussr_scope_name_hash(name) & mask;

        while (scope->index[at] != 0)
        {
            size_t position = scope->index[at] - 1;

            if (strcmp(scope->vars[position].name, name) == 0)
                return position;
            at = (at + 1) & mask;
        }
        return (size_t)-1;
    }

    for (i = 0; i < scope->count; ++i)
        if (strcmp(scope->vars[i].name, name) == 0)
            return i;
    return (size_t)-1;
}

static ussr_value_t *ussr_scope_lookup(ussr_scope_t *scope, const char *name)
{
    size_t position = ussr_scope_position(scope, name);

    return position == (size_t)-1 ? NULL : &scope->vars[position].value;
}

int ussr_scope_set(
    ussr_scope_t *scope,
    const char *name,
    const ussr_value_t *value
)
{
    size_t position;

    if (scope == NULL || name == NULL || value == NULL)
        return -1;

    position = ussr_scope_position(scope, name);
    if (position != (size_t)-1)
    {
        ussr_value_t copy = ussr_value_copy(value);
        ussr_value_free(&scope->vars[position].value);
        scope->vars[position].value = copy;
        return 0;
    }

    if (ussr_vars_set(
            &scope->vars, &scope->count, &scope->capacity, name, value) != 0)
        return -1;
    if (scope->index != NULL && scope->count * 2 < scope->index_size)
        ussr_scope_index_put(scope, scope->count - 1);
    else
        ussr_scope_index_drop(scope);
    return 0;
}

int ussr_set_variable(
    const char *name,
    const ussr_value_t *value
)
{
    ussr_locals_t *locals;
    size_t slot;

    if (name == NULL || value == NULL)
        return -1;

    locals = ussr_locals_for(name, &slot);
    if (locals != NULL)
        return ussr_locals_store(locals, slot, value);

    return ussr_scope_set(ussr_active_scope(), name, value);
}

const ussr_value_t *ussr_get_variable(const char *name)
{
    ussr_scope_t *scope;
    ussr_locals_t *locals;
    size_t slot;

    if (name == NULL)
        return NULL;

    locals = ussr_locals_for(name, &slot);
    if (locals != NULL)
        return locals->assigned[slot] ? &locals->values[slot] : NULL;

    scope = ussr_active_scope();

    return ussr_scope_lookup(scope, name);
}

const ussr_value_t *ussr_get_variable_at(
    const char *name,
    ussr_var_place_t place,
    size_t slot
)
{
    ussr_scope_t *scope = ussr_active_scope();

    if (name == NULL)
        return NULL;

    if (place == USSR_VAR_LOCAL && scope->local_depth > 0)
    {
        ussr_locals_t *top = &scope->locals[scope->local_depth - 1];

        if (slot < top->name_count)
            return top->assigned[slot] ? &top->values[slot] : NULL;
    }

    if (place == USSR_VAR_GLOBAL)
        return ussr_scope_lookup(scope, name);

    return ussr_get_variable(name);
}

int ussr_set_variable_at(
    const char *name,
    const ussr_value_t *value,
    ussr_var_place_t place,
    size_t slot
)
{
    ussr_scope_t *scope = ussr_active_scope();

    if (name == NULL || value == NULL)
        return -1;

    if (place == USSR_VAR_LOCAL && scope->local_depth > 0)
    {
        ussr_locals_t *top = &scope->locals[scope->local_depth - 1];

        if (slot < top->name_count)
            return ussr_locals_store(top, slot, value);
    }

    if (place == USSR_VAR_GLOBAL)
        return ussr_scope_set(scope, name, value);

    return ussr_set_variable(name, value);
}

static int ussr_remove_variable(const char *name)
{
    ussr_scope_t *scope;
    size_t i;

    ussr_locals_t *locals;
    size_t slot;

    if (name == NULL)
        return -1;

    locals = ussr_locals_for(name, &slot);
    if (locals != NULL)
    {
        if (locals->assigned[slot])
        {
            ussr_value_free(&locals->values[slot]);
            locals->assigned[slot] = 0;
        }
        return 0;
    }

    scope = ussr_active_scope();

    for (i = 0; i < scope->count; ++i)
    {
        if (strcmp(scope->vars[i].name, name) == 0)
        {
            free(scope->vars[i].name);
            ussr_value_free(&scope->vars[i].value);

            if (i + 1 < scope->count)
                memmove(
                    &scope->vars[i],
                    &scope->vars[i + 1],
                    (scope->count - i - 1) * sizeof(*scope->vars)
                );

            --scope->count;
            ussr_scope_index_drop(scope);
            return 0;
        }
    }

    return 0;
}

static int ussr_hash_set(
    const char *name,
    const ussr_value_t *value
)
{
    ussr_hash_entry_t *variable;
    unsigned key_length;

    if (name == NULL || value == NULL)
        return -1;

    key_length = (unsigned)strlen(name);

    HASH_FIND(
        hh,
        map,
        name,
        key_length,
        variable
    );

    if (variable != NULL)
    {
        ussr_value_t copy = ussr_value_copy(value);
        ussr_value_free(&variable->value);
        variable->value = copy;
        return 0;
    }

    variable = calloc(1, sizeof(*variable));
    if (variable == NULL)
        return -1;

    variable->name = ussr_strdup(name);
    if (variable->name == NULL)
    {
        free(variable);
        return -1;
    }

    variable->value = ussr_value_copy(value);

    HASH_ADD_KEYPTR(
        hh,
        map,
        variable->name,
        key_length,
        variable
    );

    return 0;
}

static const ussr_value_t *ussr_hash_get(const char *name)
{
    ussr_hash_entry_t *variable;

    if (name == NULL)
        return NULL;

    HASH_FIND(
        hh,
        map,
        name,
        (unsigned)strlen(name),
        variable
    );

    if (variable == NULL)
        return NULL;

    return &variable->value;
}

int ussr_hash_set_value(const char *name, const ussr_value_t *value)
{
    return ussr_hash_set(name, value);
}

const ussr_value_t *ussr_hash_get_value(const char *name)
{
    return ussr_hash_get(name);
}

void ussr_scope_mark_gc(const ussr_scope_t *scope)
{
    size_t i;
    size_t depth;

    if (scope == NULL)
        return;

    for (i = 0; i < scope->count; ++i)
        ussr_gc_mark_value(&scope->vars[i].value);

    for (depth = 0; depth < scope->local_depth; ++depth)
        for (i = 0; i < scope->locals[depth].name_count; ++i)
            if (scope->locals[depth].assigned[i])
                ussr_gc_mark_value(&scope->locals[depth].values[i]);
}

void ussr_runtime_mark_gc_roots(void)
{
    ussr_hash_entry_t *variable;

    ussr_scope_mark_gc(&ussr_default_scope);

    for (variable = map; variable != NULL; variable = variable->hh.next)
        ussr_gc_mark_value(&variable->value);
}

void ussr_print_value(const ussr_value_t *value)
{
    if (value == NULL)
    {
        printf("null\n");
        return;
    }

    switch (value->type)
    {
        case USSR_NULL:
            printf("null\n");
            break;

        case USSR_INTEGER:
            printf(USSR_INT_FMT "\n", value->data.integer);
            break;

        case USSR_REAL:
            printf("%g\n", value->data.real);
            break;

        case USSR_STRING:
            printf("%s\n", value->data.string);
            break;

        case USSR_BOOLEAN:
            printf("%s\n", value->data.boolean ? "true" : "false");
            break;

        case USSR_VECTOR:
        case USSR_STRUCT:
        case USSR_BTREE:
        {
            char *text = ussr_uno_encode(value);
            printf("%s\n", text != NULL ? text : "<unencodable>");
            free(text);
            break;
        }
    }
}

static int ussr_is_numeric(const ussr_value_t *value)
{
    return value != NULL &&
           (value->type == USSR_INTEGER ||
            value->type == USSR_REAL);
}

static double ussr_to_real(const ussr_value_t *value)
{
    if (value->type == USSR_REAL)
        return value->data.real;

    return (double)value->data.integer;
}

static int ussr_values_equal(
    const ussr_value_t *left,
    const ussr_value_t *right
)
{
    if (left == NULL || right == NULL)
        return 0;

    if (ussr_is_numeric(left) && ussr_is_numeric(right))
        return ussr_to_real(left) == ussr_to_real(right);

    if (left->type != right->type)
        return 0;

    switch (left->type)
    {
        case USSR_NULL:
            return 1;

        case USSR_INTEGER:
            return left->data.integer == right->data.integer;

        case USSR_REAL:
            return left->data.real == right->data.real;

        case USSR_BOOLEAN:
            return left->data.boolean == right->data.boolean;

        case USSR_STRING:
            return strcmp(
                left->data.string,
                right->data.string
            ) == 0;

        case USSR_VECTOR:
            /* Reference types: same underlying object, not
             * same-shaped contents. Compare encode()d text yourself
             * for structural equality. */
            return left->data.vector == right->data.vector;

        case USSR_STRUCT:
            return left->data.instance == right->data.instance;

        case USSR_BTREE:
            return left->data.btree == right->data.btree;
    }

    return 0;
}

static int ussr_value_truthy(const ussr_value_t *value)
{
    if (value == NULL)
        return 0;

    switch (value->type)
    {
        case USSR_NULL:
            return 0;

        case USSR_BOOLEAN:
            return value->data.boolean != 0;

        case USSR_INTEGER:
            return value->data.integer != 0;

        case USSR_REAL:
            return value->data.real != 0.0;

        case USSR_STRING:
            return value->data.string != NULL &&
                   value->data.string[0] != '\0';

        case USSR_VECTOR:
            return ussr_vector_length(value->data.vector) > 0;

        case USSR_STRUCT:
            return 1;

        case USSR_BTREE:
            return ussr_btree_count(value->data.btree) > 0;
    }

    return 0;
}

static int ussr_expression_evaluate(
    const ussr_expression_t *expression,
    ussr_value_t *result
)
{
    ussr_value_t left;
    ussr_value_t right;
    const ussr_value_t *variable_value;

    if (expression == NULL || result == NULL)
        return -1;

    *result = ussr_null();

    switch (expression->type)
    {
        case USSR_EXPR_VALUE:
            *result = ussr_value_copy(&expression->data.value);
            return 0;

        case USSR_EXPR_VARIABLE:
            variable_value = ussr_get_variable(
                expression->data.variable
            );

            if (variable_value == NULL)
            {
                fprintf(
                    stderr,
                    "USSR: undefined variable '%s'\n",
                    expression->data.variable
                );
                return -1;
            }

            *result = ussr_value_copy(variable_value);
            return 0;

        case USSR_EXPR_UNARY:
            if (ussr_expression_evaluate(
                    expression->data.unary.operand,
                    &right) != 0)
                return -1;

            if (!ussr_is_numeric(&right))
            {
                fprintf(
                    stderr,
                    "USSR: unary '-' requires numeric operand\n"
                );
                ussr_value_free(&right);
                return -1;
            }

            if (right.type == USSR_REAL)
                *result = ussr_real(-right.data.real);
            else
                *result = ussr_integer(-right.data.integer);

            ussr_value_free(&right);
            return 0;

        case USSR_EXPR_BINARY:
            break;
    }

    if (ussr_expression_evaluate(
            expression->data.binary.left,
            &left) != 0)
        return -1;

    if (expression->data.binary.operator == USSR_OP_LOGICAL_AND ||
        expression->data.binary.operator == USSR_OP_LOGICAL_OR)
    {
        int left_truth = ussr_value_truthy(&left);

        if (expression->data.binary.operator == USSR_OP_LOGICAL_AND &&
            !left_truth)
        {
            *result = ussr_boolean(0);
            ussr_value_free(&left);
            return 0;
        }

        if (expression->data.binary.operator == USSR_OP_LOGICAL_OR &&
            left_truth)
        {
            *result = ussr_boolean(1);
            ussr_value_free(&left);
            return 0;
        }
    }

    if (ussr_expression_evaluate(
            expression->data.binary.right,
            &right) != 0)
    {
        ussr_value_free(&left);
        return -1;
    }

    switch (expression->data.binary.operator)
    {
        case USSR_OP_ADD:
        case USSR_OP_SUB:
        case USSR_OP_MUL:
            if (!ussr_is_numeric(&left) ||
                !ussr_is_numeric(&right))
            {
                fprintf(
                    stderr,
                    "USSR: arithmetic requires numeric operands\n"
                );
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            if (left.type == USSR_INTEGER &&
                right.type == USSR_INTEGER)
            {
                ussr_int_t a = left.data.integer;
                ussr_int_t b = right.data.integer;

                if (expression->data.binary.operator == USSR_OP_ADD)
                    *result = ussr_integer(ussr_int_add(a, b));
                else if (expression->data.binary.operator == USSR_OP_SUB)
                    *result = ussr_integer(ussr_int_sub(a, b));
                else
                    *result = ussr_integer(ussr_int_mul(a, b));
            }
            else
            {
                double a = ussr_to_real(&left);
                double b = ussr_to_real(&right);

                if (expression->data.binary.operator == USSR_OP_ADD)
                    *result = ussr_real(a + b);
                else if (expression->data.binary.operator == USSR_OP_SUB)
                    *result = ussr_real(a - b);
                else
                    *result = ussr_real(a * b);
            }
            break;

        case USSR_OP_DIV:
            if (!ussr_is_numeric(&left) ||
                !ussr_is_numeric(&right))
            {
                fprintf(
                    stderr,
                    "USSR: division requires numeric operands\n"
                );
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            if ((right.type == USSR_INTEGER &&
                 right.data.integer == 0) ||
                (right.type == USSR_REAL &&
                 right.data.real == 0.0))
            {
                fprintf(stderr, "USSR: division by zero\n");
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            if (left.type == USSR_INTEGER &&
                right.type == USSR_INTEGER)
            {
                /* MIN / -1 overflows (and traps); it wraps to MIN. */
                *result = ussr_integer(
                    right.data.integer == -1
                        ? ussr_int_sub(0, left.data.integer)
                        : left.data.integer / right.data.integer
                );
            }
            else
            {
                *result = ussr_real(
                    ussr_to_real(&left) /
                    ussr_to_real(&right)
                );
            }
            break;

        case USSR_OP_MOD:
            if (left.type != USSR_INTEGER ||
                right.type != USSR_INTEGER)
            {
                fprintf(
                    stderr,
                    "USSR: modulo requires integer operands\n"
                );
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            if (right.data.integer == 0)
            {
                fprintf(stderr, "USSR: modulo by zero\n");
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            *result = ussr_integer(
                ussr_int_mod(left.data.integer, right.data.integer)
            );
            break;

        case USSR_OP_LOGICAL_AND:
            *result = ussr_boolean(
                ussr_value_truthy(&left) &&
                ussr_value_truthy(&right)
            );
            break;

        case USSR_OP_LOGICAL_OR:
            *result = ussr_boolean(
                ussr_value_truthy(&left) ||
                ussr_value_truthy(&right)
            );
            break;

        case USSR_OP_SHIFT_LEFT:
        case USSR_OP_SHIFT_RIGHT:
            if (left.type != USSR_INTEGER ||
                right.type != USSR_INTEGER ||
                right.data.integer < 0 ||
                right.data.integer >= 64)
            {
                fprintf(
                    stderr,
                    "USSR: shift requires integer operands and a valid shift count\n"
                );
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            if (expression->data.binary.operator == USSR_OP_SHIFT_LEFT)
            {
                *result = ussr_integer(
                    (ussr_int_t)((uint64_t)left.data.integer <<
                                 right.data.integer)
                );
            }
            else
            {
                *result = ussr_integer(
                    (ussr_int_t)((uint64_t)left.data.integer >>
                                 right.data.integer)
                );
            }
            break;

        case USSR_OP_BITWISE_XOR:
        case USSR_OP_BITWISE_AND:
        case USSR_OP_BITWISE_OR:
            if (left.type != USSR_INTEGER ||
                right.type != USSR_INTEGER)
            {
                fprintf(
                    stderr,
                    "USSR: bitwise operators require integer operands\n"
                );
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            if (expression->data.binary.operator == USSR_OP_BITWISE_XOR)
                *result = ussr_integer(
                    left.data.integer ^ right.data.integer
                );
            else if (expression->data.binary.operator == USSR_OP_BITWISE_AND)
                *result = ussr_integer(
                    left.data.integer & right.data.integer
                );
            else
                *result = ussr_integer(
                    left.data.integer | right.data.integer
                );
            break;

        case USSR_OP_GT:
        case USSR_OP_LT:
        case USSR_OP_GE:
        case USSR_OP_LE:
            if (!ussr_is_numeric(&left) ||
                !ussr_is_numeric(&right))
            {
                fprintf(
                    stderr,
                    "USSR: ordered comparison requires numeric operands\n"
                );
                ussr_value_free(&left);
                ussr_value_free(&right);
                return -1;
            }

            {
                double a = ussr_to_real(&left);
                double b = ussr_to_real(&right);
                int value = 0;

                switch (expression->data.binary.operator)
                {
                    case USSR_OP_GT:
                        value = a > b;
                        break;
                    case USSR_OP_LT:
                        value = a < b;
                        break;
                    case USSR_OP_GE:
                        value = a >= b;
                        break;
                    case USSR_OP_LE:
                        value = a <= b;
                        break;
                    default:
                        break;
                }

                *result = ussr_boolean(value);
            }
            break;

        case USSR_OP_EQ:
            *result = ussr_boolean(
                ussr_values_equal(&left, &right)
            );
            break;

        case USSR_OP_NE:
            *result = ussr_boolean(
                !ussr_values_equal(&left, &right)
            );
            break;
    }

    ussr_value_free(&left);
    ussr_value_free(&right);

    return 0;
}

int ussr_argument_evaluate(
    const ussr_argument_t *argument,
    ussr_value_t *result
)
{
    const char *key;
    const ussr_value_t *value;

    if (argument == NULL || result == NULL)
        return -1;

    *result = ussr_null();

    if (argument->type == USSR_ARGUMENT_VALUE)
    {
        *result = ussr_value_copy(&argument->data.value);
        return 0;
    }

    if (argument->type == USSR_ARGUMENT_EXPRESSION)
        return ussr_expression_evaluate(
            argument->data.expression,
            result
        );

    if (argument->type == USSR_ARGUMENT_LOOKUP)
    {
        if (argument->data.expression == NULL ||
            argument->data.expression->type != USSR_EXPR_VARIABLE)
        {
            fprintf(stderr, "USSR: hash lookup requires a key identifier\n");
            return -1;
        }

        key = argument->data.expression->data.variable;
        value = ussr_hash_get(key);

        if (value == NULL)
        {
            fprintf(stderr, "USSR: undefined hash key '%s'\n", key);
            return -1;
        }

        *result = ussr_value_copy(value);
        return 0;
    }

    if (argument->type == USSR_ARGUMENT_UNO_LITERAL)
        return ussr_uno_decode(argument->data.uno_text, result) == 0 ? 0 : -1;

    fprintf(
        stderr,
        "USSR: command block cannot be used as a value\n"
    );
    return -1;
}

static int ussr_execute_list(
    ussr_command_list_t *list
)
{
    ussr_command_t *command;

    if (list == NULL)
        return 0;

    command = list->head;

    while (command != NULL)
    {
        if (ussr_command_is_definition(command))
        {
            ussr_argument_t *body_argument;
            char **parameter_names;
            size_t parameter_count;
            size_t i;
            int result;

            body_argument =
                &command->arguments[
                    command->argument_count - 1
                ];

            parameter_count =
                command->argument_count - 1;

            parameter_names = calloc(
                parameter_count,
                sizeof(*parameter_names)
            );

            if (parameter_names == NULL &&
                parameter_count != 0)
                return -1;

            for (i = 0; i < parameter_count; ++i)
            {
                if (command->arguments[i].type !=
                    USSR_ARGUMENT_EXPRESSION ||
                    command->arguments[i].data.expression == NULL ||
                    command->arguments[i].data.expression->type !=
                    USSR_EXPR_VARIABLE)
                {
                    fprintf(
                        stderr,
                        "USSR: definition '%s' "
                        "parameters must be identifiers\n",
                        command->name
                    );

                    free(parameter_names);
                    return -1;
                }

                parameter_names[i] =
                    command->arguments[i]
                        .data.expression
                        ->data.variable;
            }

            result = ussr_define_command(
                command->name,
                command->return_name,
                parameter_names,
                parameter_count,
                body_argument->data.command_list
            );

            free(parameter_names);

            if (result != 0)
                return -1;

            /*
             * Ownership of the body has now moved into
             * the definition. Don't execute it.
             */
        }
        else
        {
            {
                int execute_result;

                execute_result = ussr_execute_command(
                    command->path,
                    command->name,
                    command->return_name,
                    command->arguments,
                    command->argument_count
                );

                if (execute_result != USSR_EXEC_OK)
                    return execute_result;
            }
        }

        command = command->next;
    }

    return 0;
}

static int ussr_execute_if(
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    ussr_value_t condition;
    ussr_value_t result;

    if (argument_count < 2 || argument_count > 3)
    {
        fprintf(
            stderr,
            "USSR: if expects condition and then block, "
            "optionally an else block\n"
        );
        return -1;
    }

    if (ussr_argument_evaluate(&arguments[0], &condition) != 0)
        return -1;

    if (condition.type == USSR_BOOLEAN)
    {
        /* already boolean */
    }

    if (condition.type == USSR_NULL ||
        condition.type == USSR_BOOLEAN ||
        condition.type == USSR_INTEGER ||
        condition.type == USSR_REAL ||
        condition.type == USSR_STRING)
    {
        int true_condition = ussr_value_truthy(&condition);

        ussr_value_free(&condition);

        if (true_condition)
        {
            if (arguments[1].type != USSR_ARGUMENT_COMMAND_LIST)
            {
                fprintf(stderr, "USSR: if then argument must be a block\n");
                return -1;
            }

            {
                int execute_result = ussr_execute_list(
                    arguments[1].data.command_list
                );

                if (execute_result != USSR_EXEC_OK)
                    return execute_result;
            }
        }
        else if (argument_count == 3)
        {
            if (arguments[2].type != USSR_ARGUMENT_COMMAND_LIST)
            {
                fprintf(stderr, "USSR: if else argument must be a block\n");
                return -1;
            }

            {
                int execute_result = ussr_execute_list(
                    arguments[2].data.command_list
                );

                if (execute_result != USSR_EXEC_OK)
                    return execute_result;
            }
        }

        result = ussr_boolean(true_condition);

        if (return_name != NULL)
        {
            if (ussr_set_variable(return_name, &result) != 0)
                return -1;
        }

        return 0;
    }

    ussr_value_free(&condition);
    return -1;
}

int ussr_execute_do_loop(const char *return_name,ussr_argument_t *arguments,size_t argument_count)
{
    unsigned long iterations = 0;
    ussr_value_t condition;
    ussr_value_t result;

    // Проверяем количество аргументов: 1-й — блок команд, 2-й — условие
    if (argument_count != 2)
    {
        fprintf(
            stderr,
            "USSR: do_loop expects block and condition\n"
        );
        return -1;
    }

    // Проверяем, что первый аргумент действительно является списком команд
    if (arguments[0].type != USSR_ARGUMENT_COMMAND_LIST)
    {
        fprintf(stderr, "USSR: do_loop block is required as the first argument\n");
        return -1;
    }

    while (1)
    {
        // Защита от бесконечного цикла
        if (++iterations > USSR_MAX_LOOP_ITERATIONS)
        {
            fprintf(
                stderr,
                "USSR: do_loop exceeded maximum iterations\n"
            );
            return -1;
        }

        // Выполняем тело цикла (первый аргумент)
        int execute_result = ussr_execute_list(
            arguments[0].data.command_list
        );

        if (execute_result == USSR_EXEC_BREAK)
            break;

        if (execute_result == USSR_EXEC_CONTINUE)
        {
            // При continue в do-while мы всё равно должны проверить условие перед следующим шагом
            goto evaluate_condition;
        }

        if (execute_result != USSR_EXEC_OK)
            return execute_result;

    evaluate_condition:
        // Вычисляем условие (второй аргумент) после выполнения тела
        if (ussr_argument_evaluate(
                &arguments[1],
                &condition) != 0)
            return -1;

        if (!ussr_value_truthy(&condition))
        {
            ussr_value_free(&condition);
            break;
        }

        ussr_value_free(&condition);
    }

    // Записываем результат выполнения (истина/1)
    result = ussr_boolean(1);

    if (return_name != NULL)
    {
        if (ussr_set_variable(return_name, &result) != 0)
            return -1;
    }

    return 0;
}

static int ussr_execute_while(
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    unsigned long iterations = 0;
    ussr_value_t condition;
    ussr_value_t result;

    if (argument_count != 2)
    {
        fprintf(
            stderr,
            "USSR: while expects condition and block\n"
        );
        return -1;
    }

    if (arguments[1].type != USSR_ARGUMENT_COMMAND_LIST)
    {
        fprintf(stderr, "USSR: while block is required\n");
        return -1;
    }

    while (1)
    {
        if (ussr_argument_evaluate(
                &arguments[0],
                &condition) != 0)
            return -1;

        if (!ussr_value_truthy(&condition))
        {
            ussr_value_free(&condition);
            break;
        }

        ussr_value_free(&condition);

        if (++iterations > USSR_MAX_LOOP_ITERATIONS)
        {
            fprintf(
                stderr,
                "USSR: while loop exceeded maximum iterations\n"
            );
            return -1;
        }

        {
            int execute_result = ussr_execute_list(
                arguments[1].data.command_list
            );

            if (execute_result == USSR_EXEC_BREAK)
                break;

            if (execute_result == USSR_EXEC_CONTINUE)
                continue;

            if (execute_result != USSR_EXEC_OK)
                return execute_result;
        }
    }

    result = ussr_boolean(1);

    if (return_name != NULL)
    {
        if (ussr_set_variable(return_name, &result) != 0)
            return -1;
    }

    return 0;
}

static int
ussr_command_is_executable(const char *path)
{
    if (path == NULL)
        return 0;

#ifdef _WIN32
    return _access(path, 0) == 0;
#else
    return access(path, X_OK) == 0;
#endif
}

static char *
ussr_find_external_command(const char *command)
{
    const char *path;
    const char *start;
    const char *end;
    size_t directory_length;
    size_t command_length;
    size_t length;
    char *candidate;

    if (command == NULL || *command == '\0')
        return NULL;

    /*
     * A command containing '/' is already a path.
     */
    if (strchr(command, '/') != NULL)
    {
        if (ussr_command_is_executable(command))
            return ussr_strdup(command);
#ifdef _WIN32
        if (strstr(command, ".exe") == NULL)
        {
            size_t n = strlen(command);
            candidate = malloc(n + 5);
            if (candidate == NULL) return NULL;
            memcpy(candidate, command, n);
            memcpy(candidate + n, ".exe", 5);
            if (ussr_command_is_executable(candidate))
                return candidate;
            free(candidate);
        }
#endif
        return NULL;
    }

    /*
     * Search PATH first.
     */
    path = getenv("PATH");

    if (path != NULL)
    {
        start = path;
        command_length = strlen(command);

        while (*start != '\0')
        {
            end = strchr(start, ':');

            if (end == NULL)
                end = start + strlen(start);

            directory_length = (size_t)(end - start);

            /*
             * Empty PATH component means current directory.
             */
            if (directory_length == 0)
            {
                length = 2 + command_length;

                candidate = malloc(length);

                if (candidate == NULL)
                    return NULL;

                snprintf(
                    candidate,
                    length,
                    "./%s",
                    command
                );
            }
            else
            {
                length =
                    directory_length +
                    1 +
                    command_length +
                    1;

                candidate = malloc(length);

                if (candidate == NULL)
                    return NULL;

                snprintf(
                    candidate,
                    length,
                    "%.*s/%s",
                    (int)directory_length,
                    start,
                    command
                );
            }

            if (ussr_command_is_executable(candidate))
                return candidate;

#ifdef _WIN32
            if (strstr(command, ".exe") == NULL)
            {
                size_t candidate_length = strlen(candidate);
                char *exe_candidate = malloc(candidate_length + 5);
                if (exe_candidate == NULL)
                {
                    free(candidate);
                    return NULL;
                }
                memcpy(exe_candidate, candidate, candidate_length);
                memcpy(exe_candidate + candidate_length, ".exe", 5);
                free(candidate);
                candidate = exe_candidate;
                if (ussr_command_is_executable(candidate))
                    return candidate;
            }
#endif

            free(candidate);

            if (*end == '\0')
                break;

            start = end + 1;
        }
    }

    /*
     * Finally check the current working directory explicitly.
     */
    length = 2 + strlen(command);

    candidate = malloc(length);

    if (candidate == NULL)
        return NULL;

    snprintf(candidate, length, "./%s", command);

    if (ussr_command_is_executable(candidate))
        return candidate;

#ifdef _WIN32
    if (strstr(command, ".exe") == NULL)
    {
        size_t candidate_length = strlen(candidate);
        char *exe_candidate = malloc(candidate_length + 5);
        if (exe_candidate == NULL)
        {
            free(candidate);
            return NULL;
        }
        memcpy(exe_candidate, candidate, candidate_length);
        memcpy(exe_candidate + candidate_length, ".exe", 5);
        free(candidate);
        candidate = exe_candidate;
        if (ussr_command_is_executable(candidate))
            return candidate;
    }
#endif

    free(candidate);

    return NULL;
}

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#endif

// Вспомогательная функция для глубокой очистки всех ресурсов (DRY-подход)
static void free_external_resources(char **argv, size_t allocated_argv_count, ussr_value_t *values, size_t allocated_values_count, char *path)
{
    if (argv)
    {
        // Освобождаем только те строки, которые были выделены через ussr_strdup (индексы от 1 до allocated_argv_count)
        for (size_t j = 0; j < allocated_argv_count; ++j)
        {
            if (argv[j + 1])
            {
                free(argv[j + 1]);
            }
        }
        free(argv);
    }

    if (values)
    {
        for (size_t j = 0; j < allocated_values_count; ++j)
        {
            ussr_value_free(&values[j]);
        }
        free(values);
    }

    if (path)
    {
        free(path);
    }
}

/*
 * Shared helper: resolve the command path and build an argv vector
 * from already-evaluated values. argv[0] is the resolved path.
 * On success the caller frees with free_external_resources().
 */
static int
ussr_external_build_argv(
    const char *command,
    const ussr_value_t *values,
    size_t value_count,
    char **out_path,
    char ***out_argv
)
{
    char *path = NULL;
    char **argv = NULL;
    size_t i;

    path = ussr_find_external_command(command);

#if defined(_WIN32) || defined(_WIN64)
    if (path == NULL)
    {
        char win_cmd_buffer[MAX_PATH];
        char full_path_buffer[MAX_PATH];
        char *file_part = NULL;


        if (strstr(command, ".exe") == NULL && strstr(command, ".EXE") == NULL)
        {
            snprintf(win_cmd_buffer, sizeof(win_cmd_buffer), "%s.exe", command);
        }
        else
        {
            snprintf(win_cmd_buffer, sizeof(win_cmd_buffer), "%s", command);
        }


        DWORD search_result = SearchPathA(
            NULL,
            win_cmd_buffer,
            NULL,
            MAX_PATH,
            full_path_buffer,
            &file_part
        );

        if (search_result > 0 && search_result < MAX_PATH)
        {
            path = ussr_strdup(full_path_buffer);
        }
    }
#endif

    if (path == NULL)
    {
        fprintf(stderr, "USSR: command not found: %s\n", command);
        snprintf(ussr_missing_command, sizeof(ussr_missing_command), "%s", command);
        return -1;
    }

    argv = calloc(value_count + 2, sizeof(*argv));
    if (argv == NULL)
    {
        free(path);
        return -1;
    }

    argv[0] = path;

    for (i = 0; i < value_count; ++i)
    {
        if (values[i].type != USSR_STRING)
        {
            /*
             * Convert numeric/boolean/null values to their
             * textual representation for exec().
             */
            char buffer[64];

            switch (values[i].type)
            {
                case USSR_INTEGER:
                    snprintf(buffer, sizeof(buffer), USSR_INT_FMT, values[i].data.integer);
                    break;

                case USSR_REAL:
                    snprintf(buffer, sizeof(buffer), "%.17g", values[i].data.real);
                    break;

                case USSR_BOOLEAN:
                    snprintf(buffer, sizeof(buffer), "%s", values[i].data.boolean ? "true" : "false");
                    break;

                case USSR_NULL:
                    snprintf(buffer, sizeof(buffer), "null");
                    break;

                default:
                    buffer[0] = '\0';
                    break;
            }

            argv[i + 1] = ussr_strdup(buffer);
        }
        else
        {
            argv[i + 1] = ussr_strdup(values[i].data.string);
        }

        if (argv[i + 1] == NULL)
        {
            free_external_resources(argv, i, NULL, 0, path);
            return -1;
        }
    }

    argv[value_count + 1] = NULL;

    *out_path = path;
    *out_argv = argv;
    return 0;
}

int
ussr_external_spawn_values(
    const char *command,
    const ussr_value_t *values,
    size_t value_count,
    ussr_child_t *child
)
{
    char *path = NULL;
    char **argv = NULL;
    int status;

    if (command == NULL || child == NULL)
        return -1;

    if (ussr_external_build_argv(
            command, values, value_count, &path, &argv) != 0)
        return -1;

#ifndef _WIN32
    {
        /* USSR_EXTERNAL_OUTPUT: the command's stdout and stderr to a file
         * made anew, where there is no shell to redirect them */
        char *output_path = ussr_env_get("USSR_EXTERNAL_OUTPUT");

        if (output_path != NULL && output_path[0] != '\0')
        {
            int fd = open(output_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);

            free(output_path);
            if (fd < 0)
            {
                free_external_resources(argv, value_count, NULL, 0, path);
                return -1;
            }
            fflush(stdout);
            fflush(stderr);
            child->pid = -1;
            status = ussr_process_spawn_fds(path, argv, -1, fd, fd, &child->pid);
            close(fd);
            if (status != 0)
                child->pid = -1;
            free_external_resources(argv, value_count, NULL, 0, path);
            return status;
        }
        free(output_path);
    }
#endif
    status = ussr_process_spawn(
        path,
        argv,
        child
    );

    free_external_resources(argv, value_count, NULL, 0, path);

    return status;
}

static int
ussr_execute_external(
    const char *command,
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    char *path = NULL;
    char **argv = NULL;
    ussr_value_t *values = NULL;
    size_t i;
    long exit_code = 0;
    ussr_value_t result;

    values = calloc(argument_count, sizeof(*values));
    if (values == NULL && argument_count != 0)
        return -1;

    for (i = 0; i < argument_count; ++i)
    {
        if (ussr_argument_evaluate(&arguments[i], &values[i]) != 0)
        {
            free_external_resources(NULL, 0, values, i, NULL);
            return -1;
        }
    }

    if (ussr_external_build_argv(
            command, values, argument_count, &path, &argv) != 0)
    {
        free_external_resources(NULL, 0, values, argument_count, NULL);
        return -1;
    }

    ussr_process_t proc;
    memset(&proc, 0, sizeof(ussr_process_t)); 
    
    proc.program = path;
    proc.argv = (char *const *)argv;
    proc.stdin_data = NULL;
    proc.stdout_data = NULL;
    proc.capture_stdout = 0;
    /* USSR_EXTERNAL_OUTPUT: a file for the command's stdout and stderr,
     * where there is no shell to redirect them */
    char *output_path = ussr_env_get("USSR_EXTERNAL_OUTPUT");
    if (output_path != NULL && output_path[0] == '\0')
    {
        free(output_path);
        output_path = NULL;
    }
    proc.output_path = output_path;

    int run_status = ussr_process_run(&proc, (int *)&exit_code);
    free(output_path);

    if (run_status != 0)
    {
        free_external_resources(argv, argument_count, values, argument_count, path);
        return -1;
    }

    free_external_resources(argv, argument_count, values, argument_count, path);

    /*
     * ussr_run_process() already normalized the platform-specific
     * exit/termination status into a single shell-style exit code.
     */
    result = ussr_integer(exit_code);

    if (ussr_set_variable(return_name, &result) != 0)
    {
        ussr_value_free(&result);
        return -1;
    }

    ussr_value_free(&result);

    return 0;
}


static int
ussr_execute_external_io(
    const char *command,
    const ussr_value_t *values,
    size_t value_count,
    const char *input,
    char **output,
    ussr_value_t *result
)
{
#ifndef _WIN32
    char *path;
    char **argv;
    ussr_value_t *copies;
    FILE *input_file = NULL;
    FILE *output_file = NULL;
    size_t i;
    pid_t pid;
    int status;
    char *text = NULL;

    if (command == NULL || result == NULL || output == NULL)
        return -1;

    *output = NULL;
    *result = ussr_null();

    path = ussr_find_external_command(command);
    if (path == NULL)
    {
        fprintf(stderr, "USSR: command not found: %s\n", command);
        snprintf(ussr_missing_command, sizeof(ussr_missing_command), "%s", command);
        return -1;
    }

    argv = calloc(value_count + 2, sizeof(*argv));
    copies = calloc(value_count, sizeof(*copies));
    if (argv == NULL || (copies == NULL && value_count != 0))
    {
        free(argv);
        free(copies);
        free(path);
        return -1;
    }

    argv[0] = path;
    for (i = 0; i < value_count; ++i)
    {
        char buffer[64];
        const char *text_value;

        copies[i] = ussr_value_copy(&values[i]);
        switch (copies[i].type)
        {
            case USSR_STRING:
                text_value = copies[i].data.string;
                argv[i + 1] = ussr_strdup(text_value);
                break;
            case USSR_INTEGER:
                snprintf(buffer, sizeof(buffer), USSR_INT_FMT, copies[i].data.integer);
                argv[i + 1] = ussr_strdup(buffer);
                break;
            case USSR_REAL:
                snprintf(buffer, sizeof(buffer), "%.17g", copies[i].data.real);
                argv[i + 1] = ussr_strdup(buffer);
                break;
            case USSR_BOOLEAN:
                argv[i + 1] = ussr_strdup(copies[i].data.boolean ? "true" : "false");
                break;
            case USSR_NULL:
                argv[i + 1] = ussr_strdup("null");
                break;
            default:
                argv[i + 1] = ussr_strdup("");
                break;
        }
        if (argv[i + 1] == NULL)
            goto io_fail;
    }
    argv[value_count + 1] = NULL;

    if (input != NULL)
    {
        input_file = tmpfile();
        if (input_file == NULL)
            goto io_fail;
        if (fwrite(input, 1, strlen(input), input_file) != strlen(input))
            goto io_fail;
        fflush(input_file);
        rewind(input_file);
    }

    output_file = tmpfile();
    if (output_file == NULL)
        goto io_fail;

    {
        int child;

        if (ussr_process_spawn_fds(path, argv,
                input_file != NULL ? fileno(input_file) : -1,
                fileno(output_file), -1, &child) != 0)
        {
            perror("USSR: posix_spawn");
            goto io_fail;
        }
        pid = (pid_t)child;
    }

    do
    {
        if (waitpid(pid, &status, 0) < 0)
        {
            if (errno == EINTR)
                continue;
            perror("USSR: waitpid");
            goto io_fail;
        }
        break;
    } while (1);

    fflush(output_file);
    if (fseek(output_file, 0, SEEK_END) != 0)
        goto io_fail;
    {
        long size = ftell(output_file);
        if (size < 0)
            goto io_fail;
        rewind(output_file);
        text = malloc((size_t)size + 1);
        if (text == NULL)
            goto io_fail;
        if (size != 0 && fread(text, 1, (size_t)size, output_file) != (size_t)size)
            goto io_fail;
        text[size] = '\0';
    }

    if (WIFEXITED(status))
        *result = ussr_integer((ussr_int_t)WEXITSTATUS(status));
    else if (WIFSIGNALED(status))
        *result = ussr_integer(128 + (ussr_int_t)WTERMSIG(status));
    else
        *result = ussr_integer(-1);

    *output = text;
    text = NULL;

    for (i = 0; i < value_count; ++i)
    {
        free(argv[i + 1]);
        ussr_value_free(&copies[i]);
    }
    free(argv);
    free(copies);
    free(path);
    if (input_file != NULL) fclose(input_file);
    if (output_file != NULL) fclose(output_file);
    return 0;

io_fail:
    free(text);
    if (input_file != NULL) fclose(input_file);
    if (output_file != NULL) fclose(output_file);
    for (i = 0; i < value_count; ++i)
    {
        free(argv != NULL ? argv[i + 1] : NULL);
        if (copies != NULL) ussr_value_free(&copies[i]);
    }
    free(argv);
    free(copies);
    free(path);
    return -1;
#else
    (void)command;
    (void)values;
    (void)value_count;
    (void)input;
    (void)output;
    (void)result;
    fprintf(stderr, "USSR: command chaining is not available on this platform\n");
    return -1;
#endif
}

int ussr_external_execute_values_io(
    const char *command,
    const ussr_value_t *values,
    size_t value_count,
    const char *input,
    char **output,
    ussr_value_t *result
)
{
    return ussr_execute_external_io(
        command, values, value_count, input, output, result
    );
}

int ussr_external_execute_values(
    const char *command,
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *result
)
{
    ussr_argument_t *arguments;
    size_t i;
    int status;

    if (command == NULL || result == NULL)
        return -1;

    arguments = calloc(value_count, sizeof(*arguments));
    if (arguments == NULL && value_count != 0)
        return -1;

    for (i = 0; i < value_count; ++i)
    {
        arguments[i].type = USSR_ARGUMENT_VALUE;
        arguments[i].assignment = 0;
        arguments[i].data.value = ussr_value_copy(&values[i]);
    }

    status = ussr_execute_external(
        command,
        "__ussr_external_result",
        arguments,
        value_count
    );

    for (i = 0; i < value_count; ++i)
        ussr_value_free(&arguments[i].data.value);
    free(arguments);

    if (status != 0)
        return status;

    {
        const ussr_value_t *stored =
            ussr_get_variable("__ussr_external_result");
        if (stored == NULL)
            *result = ussr_null();
        else
            *result = ussr_value_copy(stored);
    }

    return 0;
}

int
ussr_execute_eval(
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    ussr_value_t source;
    ussr_value_t result;
    ussr_command_list_t *program;
    YY_BUFFER_STATE buffer;
    int parse_result;

    if (return_name == NULL)
        return -1;

    if (argument_count != 1)
    {
        fprintf(
            stderr,
            "USSR: eval expects 1 parameter\n"
        );
        return -1;
    }

    if (ussr_argument_evaluate(
            &arguments[0],
            &source) != 0)
        return -1;

    if (source.type != USSR_STRING)
    {
        fprintf(
            stderr,
            "USSR: eval requires a string parameter\n"
        );

        ussr_value_free(&source);
        return -1;
    }

    /*
     * Save the current parsed program because yyparse()
     * writes to the global parser result.
     */
    program = ussr_parsed_program;
    ussr_parsed_program = NULL;

    ussr_parse_begin("<eval>", NULL, NULL);
    buffer = yy_scan_string(source.data.string);

    if (buffer == NULL)
    {
        ussr_parsed_program = program;
        ussr_value_free(&source);

        fprintf(
            stderr,
            "USSR: eval could not create parser buffer\n"
        );

        return -1;
    }

    parse_result = yyparse();

    yy_delete_buffer(buffer);

    ussr_value_free(&source);

    if (parse_result != 0 ||
        ussr_parsed_program == NULL)
    {
        ussr_parsed_program = program;

        fprintf(
            stderr,
            "USSR: eval syntax error\n"
        );

        return -1;
    }

    /*
     * Execute the dynamically parsed program.
     */
    if (ussr_execute_program(ussr_parsed_program) != 0)
    {
        ussr_command_list_free(ussr_parsed_program);
        ussr_parsed_program = program;

        return -1;
    }

    /*
     * eval returns the value of its return variable.
     */
    {
        const ussr_value_t *value;

        value = ussr_get_variable(return_name);

        if (value == NULL)
        {
            result = ussr_null();
        }
        else
        {
            result = ussr_value_copy(value);
        }
    }

    ussr_command_list_free(ussr_parsed_program);
    ussr_parsed_program = program;

    if (ussr_set_variable(return_name, &result) != 0)
    {
        ussr_value_free(&result);
        return -1;
    }

    ussr_value_free(&result);

    return 0;
}


static const char *ussr_scan_type_end(const char *p)
{
    if (strncmp(p, "STR", 3) == 0)
        return p + 3;
    if (strncmp(p, "INT", 3) == 0)
        return p + 3;
    if (strncmp(p, "REAL", 4) == 0)
        return p + 4;
    if (strncmp(p, "BOOL", 4) == 0)
        return p + 4;
    return NULL;
}

static int ussr_scan_parse_field(
    const char *type,
    const char *start,
    const char *end,
    ussr_value_t *value)
{
    size_t length;
    char *text;
    char *tail;

    while (start < end && (*start == ' ' || *start == '\t'))
        ++start;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
        --end;

    length = (size_t)(end - start);
    text = malloc(length + 1);
    if (text == NULL)
        return -1;
    memcpy(text, start, length);
    text[length] = '\0';

    *value = ussr_null();

    if (strncmp(type, "STR", 3) == 0)
    {
        *value = ussr_string(text);
        free(text);
        return 0;
    }

    if (strncmp(type, "INT", 3) == 0)
    {
        ussr_int_t n;

        errno = 0;
        n = strtoll(text, &tail, 10);
        if (tail == text || *tail != '\0' || errno == ERANGE)
        {
            free(text);
            return -1;
        }
        *value = ussr_integer(n);
        free(text);
        return 0;
    }

    if (strncmp(type, "REAL", 4) == 0)
    {
        double n = strtod(text, &tail);
        if (tail == text || *tail != '\0')
        {
            free(text);
            return -1;
        }
        *value = ussr_real(n);
        free(text);
        return 0;
    }

    if (strncmp(type, "BOOL", 4) == 0)
    {
        if (strcmp(text, "true") == 0 || strcmp(text, "1") == 0)
            *value = ussr_boolean(1);
        else if (strcmp(text, "false") == 0 || strcmp(text, "0") == 0)
            *value = ussr_boolean(0);
        else
        {
            free(text);
            return -1;
        }
        free(text);
        return 0;
    }

    free(text);
    return -1;
}

static int ussr_execute_scan(
    const char *format,
    ussr_command_t *command)
{
    const char *spec = NULL;
    const char *p;
    const char *q;
    const char *field;
    const char *next;
    char line[4096];
    ussr_value_t values[256];
    size_t count = 0;
    size_t i;

    if (format == NULL || command == NULL || command->argument_count < 2)
        return -1;

    for (i = 0; i < 256; ++i)
        values[i] = ussr_null();

    for (p = format; *p != '\0'; ++p)
    {
        if ((p == format || p[-1] == ' ' || p[-1] == '\t') &&
            (strncmp(p, "STR", 3) == 0 ||
             strncmp(p, "INT", 3) == 0 ||
             strncmp(p, "REAL", 4) == 0 ||
             strncmp(p, "BOOL", 4) == 0))
        {
            q = ussr_scan_type_end(p);
            if (q != NULL &&
                (*q == '\0' || *q == ';' || *q == ' ' || *q == '\t'))
            {
                spec = p;
                break;
            }
        }
    }

    if (spec == NULL)
    {
        fprintf(stderr, "USSR: scan format has no type token\n");
        return -1;
    }

    if (spec > format)
        fwrite(format, 1, (size_t)(spec - format), stdout);
    fflush(stdout);

    for (p = spec; *p != '\0'; )
    {
        q = ussr_scan_type_end(p);
        if (q == NULL || count >= 256 ||
            (*q != '\0' && *q != ';' && *q != ' ' && *q != '\t'))
            goto fail;

        ++count;
        p = q;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '\0')
            break;
        if (*p != ';')
            goto fail;
        ++p;
        while (*p == ' ' || *p == '\t')
            ++p;
    }

    if (count != command->argument_count - 1)
    {
        fprintf(stderr, "USSR: scan format/destination count mismatch\n");
        goto fail;
    }

    if (fgets(line, sizeof(line), stdin) == NULL)
        goto fail;
    line[strcspn(line, "\r\n")] = '\0';

    field = line;
    {
        int semicolon_input = strchr(line, ';') != NULL;

        for (i = 0; i < count; ++i)
        {
            const char *token = spec;
            size_t j;

            for (j = 0; j < i; ++j)
            {
                token = strchr(token, ';');
                if (token == NULL)
                    goto fail;
                ++token;
                while (*token == ' ' || *token == '\t')
                    ++token;
            }

            q = ussr_scan_type_end(token);
            if (q == NULL)
                goto fail;

            if (semicolon_input)
            {
                next = strchr(field, ';');
                if (next == NULL)
                    next = field + strlen(field);
            }
            else
            {
                while (*field == ' ' || *field == '\t')
                    ++field;
                next = field;
                while (*next != '\0' && *next != ' ' && *next != '\t')
                    ++next;
            }

            if (ussr_scan_parse_field(token, field, next, &values[i]) != 0)
            {
                fprintf(stderr, "USSR: scan input does not match format\n");
                goto fail;
            }

            if (*next == '\0')
            {
                if (i + 1 != count)
                    goto fail;
                field = next;
            }
            else if (semicolon_input)
                field = next + 1;
            else
                field = next + 1;
        }
    }

    for (i = 0; i < count; ++i)
    {
        ussr_argument_t *destination = &command->arguments[i + 1];
        if (destination->type != USSR_ARGUMENT_EXPRESSION ||
            destination->data.expression == NULL ||
            destination->data.expression->type != USSR_EXPR_VARIABLE)
            goto fail;
        if (ussr_set_variable(
                destination->data.expression->data.variable,
                &values[i]) != 0)
            goto fail;
    }

    for (i = 0; i < count; ++i)
        ussr_value_free(&values[i]);
    return 0;

fail:
    for (i = 0; i < count && i < 256; ++i)
        ussr_value_free(&values[i]);
    return -1;
}


static uint64_t cron_previous, cron_current;
static int cron_active;

int ussr_cron_window(const char *window)
{
    char *end;
    unsigned long long previous, current;

    errno = 0;
    if (*window < '0' || *window > '9') return -1;
    previous = strtoull(window, &end, 10);
    if (errno || *end != ':') return -1;
    window = end + 1;
    if (*window < '0' || *window > '9') return -1;
    current = strtoull(window, &end, 10);
    if (errno || *end || previous >= current || current > 253402300799ULL)
        return -1;
    cron_previous = previous;
    cron_current = current;
    cron_active = 1;
    return 0;
}

static int cron_bucket(uint64_t seconds, char unit, uint64_t *bucket)
{
    switch (unit)
    {
    case 'm': *bucket = seconds / 60; return 0;
    case 'h': *bucket = seconds / 3600; return 0;
    case 'd': *bucket = seconds / 86400; return 0;
    case 'w': *bucket = (seconds + 259200) / 604800; return 0;
    case 'M':
    case 'y':
    {
        time_t clock = (time_t)seconds;
        struct tm *utc = (uint64_t)clock == seconds ? gmtime(&clock) : NULL;
        if (utc == NULL) return -1;
        *bucket = (uint64_t)(utc->tm_year - 70);
        if (unit == 'M') *bucket = *bucket * 12 + utc->tm_mon;
        return 0;
    }
    default: return -1;
    }
}

static int cron_number(const char **text, uint64_t *number)
{
    char *end;
    if (**text < '0' || **text > '9') return -1;
    errno = 0;
    *number = strtoull(*text, &end, 10);
    *text = end;
    return errno ? -1 : 0;
}

static unsigned cron_month_days(unsigned year, unsigned month)
{
    static const unsigned days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return days[month - 1] +
           (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
}

/* Count calendar occurrences through the UTC instant, including a
 * possibly shortened month when the requested day doesn't exist. */
static int cron_calendar_occurrences(uint64_t seconds, uint64_t period,
                                     unsigned month, unsigned day, uint64_t *out)
{
    time_t clock = (time_t)seconds;
    struct tm *utc = (uint64_t)clock == seconds ? gmtime(&clock) : NULL;
    if (utc == NULL) return -1;
    uint64_t index = (uint64_t)(utc->tm_year - 70) * 12 + utc->tm_mon;
    unsigned last = cron_month_days((unsigned)(utc->tm_year + 1900),
                                    (unsigned)utc->tm_mon + 1);
    unsigned due_day = day < last ? day : last;
    uint64_t start = month - 1;
    *out = 0;
    if (index >= start)
    {
        *out = (index - start) / period + 1;
        if ((index - start) % period == 0 && (unsigned)utc->tm_mday < due_day)
            --*out;
    }
    return 0;
}

static int cron_schedule_due(const char *text)
{
    const char *units = "mhdwMy";
    const uint64_t seconds[] = {60, 3600, 86400, 604800};
    uint64_t count, before, after, first, second;
    if (cron_number(&text, &count) < 0 || count == 0 || !*text) return -1;
    char unit = *text++;
    const char *kind = strchr(units, unit);
    if (!kind) return -1;
    if (!*text)
    {
        if (cron_bucket(cron_previous, unit, &before) < 0 ||
            cron_bucket(cron_current, unit, &after) < 0) return -1;
        return before / count != after / count;
    }
    if (strncmp(text, " from ", 6) != 0) return -1;
    text += 6;
    if (cron_number(&text, &first) < 0 || !*text) return -1;
    char anchor_unit = *text++;
    if (cron_number(&text, &second) < 0) return -1;

    unsigned index = (unsigned)(kind - units);
    int time_anchor = index < 3 && count <= 86400 / seconds[index];
    if (time_anchor)
    {
        if (anchor_unit != 'h' || strcmp(text, "min") || first > 23 || second > 59)
            return -1;
        first = first * 3600 + second * 60;
    }
    else
    {
        if (anchor_unit != 'M' || strcmp(text, "d") || first < 1 || first > 12 ||
            second >= cron_month_days(1972, (unsigned)first))
            return -1;
        ++second;
        if (index >= 4)
        {
            uint64_t months = count;
            if (unit == 'y') months = count > UINT64_MAX / 12 ? UINT64_MAX : count * 12;
            if (cron_calendar_occurrences(cron_previous, months, (unsigned)first,
                                          (unsigned)second, &before) < 0 ||
                cron_calendar_occurrences(cron_current, months, (unsigned)first,
                                          (unsigned)second, &after) < 0) return -1;
            return before != after;
        }
        uint64_t days = 0;
        for (unsigned month = 1; month < first; ++month)
            days += cron_month_days(1970, month);
        unsigned last = cron_month_days(1970, (unsigned)first);
        first = (days + (second < last ? second : last) - 1) * 86400;
    }
    uint64_t step = seconds[index];
    uint64_t period = count > UINT64_MAX / step ? UINT64_MAX : count * step;
    before = cron_previous < first ? 0 : (cron_previous - first) / period + 1;
    after = cron_current < first ? 0 : (cron_current - first) / period + 1;
    return before != after;
}

static int ussr_execute_cron(ussr_command_t *command, ussr_command_list_t *target)
{
    ussr_value_t interval;
    int due = -1;

    if (!cron_active)
    {
        fprintf(stderr, "USSR: cron() requires a crond scan window\n");
        return USSR_EXEC_ERROR;
    }
    if (command->next == NULL && command->argument_count == 1 &&
        ussr_argument_evaluate(&command->arguments[0], &interval) == 0)
    {
        if (interval.type == USSR_STRING)
            due = cron_schedule_due(interval.data.string);
        ussr_value_free(&interval);
    }
    if (due < 0)
        fprintf(stderr, "%s:%d: invalid cron schedule; expected for example \"1d from 19h0min\" or \"1y from 6M0d\"\n",
                command->source_file ? command->source_file : "<input>",
                command->source_line);
    else if (due && ussr_execute_list(target) != USSR_EXEC_OK)
        fprintf(stderr, "%s:%d: cron job failed\n",
                command->source_file ? command->source_file : "<input>",
                command->source_line);
    return USSR_EXEC_OK;
}

static int ussr_execute_advanced_control(
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    ussr_command_list_t *control;
    ussr_command_list_t *target;
    ussr_command_t *control_command;
    ussr_command_t *target_command;
    char *input = NULL;
    char *output = NULL;
    ussr_value_t status_value;
    ussr_int_t status = 0;
    int chained = 0;

    if (return_name == NULL ||
        arguments == NULL ||
        argument_count != 2 ||
        arguments[0].type != USSR_ARGUMENT_COMMAND_LIST ||
        arguments[1].type != USSR_ARGUMENT_COMMAND_LIST)
    {
        fprintf(
            stderr,
            "USSR: advanced control block expects a control list and a command list\n"
        );
        return USSR_EXEC_ERROR;
    }

    control = arguments[0].data.command_list;
    target = arguments[1].data.command_list;
    if (control->head && strcmp(control->head->name, "cron") == 0)
        return ussr_execute_cron(control->head, target);

    for (control_command = control->head;
         control_command != NULL;
         control_command = control_command->next)
    {
        if (strcmp(control_command->name, "chain") == 0)
        {
            ussr_value_t *values = NULL;
            size_t value_count;
            size_t i;

            if (chained ||
                (control_command->argument_count != 0 &&
                 !(control_command->argument_count == 1 &&
                   control_command->arguments[0].type == USSR_ARGUMENT_VALUE &&
                   control_command->arguments[0].data.value.type == USSR_STRING &&
                   control_command->arguments[0].data.value.data.string != NULL &&
                   control_command->arguments[0].data.value.data.string[0] == '\0')) ||
                target == NULL)
            {
                fprintf(
                    stderr,
                    "USSR: chain() expects exactly one target command list\n"
                );
                free(input);
                return USSR_EXEC_ERROR;
            }

            chained = 1;

            for (target_command = target->head;
                 target_command != NULL;
                 target_command = target_command->next)
            {
                if (target_command->name == NULL ||
                    target_command->path != NULL)
                {
                    fprintf(
                        stderr,
                        "USSR: chain target must contain command names\n"
                    );
                    free(input);
                    return USSR_EXEC_ERROR;
                }

                if (strcmp(target_command->name, "chain") == 0 ||
                    strcmp(target_command->name, "file") == 0 ||
                    strcmp(target_command->name, "filter") == 0 ||
                    strcmp(target_command->name, "reverse") == 0)
                {
                    fprintf(
                        stderr,
                        "USSR: chain target '%s' is a control command, not a system command\n",
                        target_command->name
                    );
                    free(input);
                    return USSR_EXEC_ERROR;
                }

                value_count = target_command->argument_count;
                values = calloc(
                    value_count,
                    sizeof(*values)
                );

                if (values == NULL && value_count != 0)
                {
                    free(input);
                    return USSR_EXEC_ERROR;
                }

                for (i = 0; i < value_count; ++i)
                {
                    if (target_command->arguments[i].type ==
                            USSR_ARGUMENT_COMMAND_LIST ||
                        target_command->arguments[i].type ==
                            USSR_ARGUMENT_ADVANCED_LIST ||
                        ussr_argument_evaluate(
                            &target_command->arguments[i],
                            &values[i]
                        ) != 0)
                    {
                        size_t j;
                        for (j = 0; j < i; ++j)
                            ussr_value_free(&values[j]);
                        free(values);
                        free(input);
                        return USSR_EXEC_ERROR;
                    }
                }

                if (ussr_execute_external_io(
                        target_command->name,
                        values,
                        value_count,
                        input,
                        &output,
                        &status_value
                    ) != 0)
                {
                    for (i = 0; i < value_count; ++i)
                        ussr_value_free(&values[i]);
                    free(values);
                    free(input);
                    return USSR_EXEC_ERROR;
                }

                for (i = 0; i < value_count; ++i)
                    ussr_value_free(&values[i]);
                free(values);

                free(input);
                input = output;
                output = NULL;

                if (status_value.type == USSR_INTEGER)
                    status = status_value.data.integer;

                ussr_value_free(&status_value);

                if (target_command->return_name != NULL)
                {
                    ussr_value_t command_status = ussr_integer(status);
                    if (ussr_set_variable(
                            target_command->return_name,
                            &command_status
                        ) != 0)
                    {
                        ussr_value_free(&command_status);
                        free(input);
                        return USSR_EXEC_ERROR;
                    }
                    ussr_value_free(&command_status);
                }
            }
        }
        else if (strcmp(control_command->name, "capture") == 0)
        {
            ussr_value_t captured;

            if (!chained || control_command->argument_count != 0)
            {
                fprintf(
                    stderr,
                    "USSR: capture() expects no arguments after chain()\n"
                );
                free(input);
                return USSR_EXEC_ERROR;
            }

            captured = ussr_string(input != NULL ? input : "");
            if (ussr_set_variable(control_command->return_name, &captured) != 0)
            {
                ussr_value_free(&captured);
                free(input);
                return USSR_EXEC_ERROR;
            }
            ussr_value_free(&captured);
        }
        else if (strcmp(control_command->name, "file") == 0)
        {
            ussr_value_t filename;

            if (!chained ||
                control_command->argument_count != 1 ||
                control_command->arguments[0].type ==
                    USSR_ARGUMENT_COMMAND_LIST ||
                ussr_argument_evaluate(
                    &control_command->arguments[0],
                    &filename
                ) != 0 ||
                filename.type != USSR_STRING)
            {
                fprintf(
                    stderr,
                    "USSR: file() expects one string after chain()\n"
                );
                free(input);
                return USSR_EXEC_ERROR;
            }

            {
                FILE *file = fopen(filename.data.string, "wb");
                size_t length;

                if (file == NULL)
                {
                    fprintf(
                        stderr,
                        "USSR: cannot open '%s': %s\n",
                        filename.data.string,
                        strerror(errno)
                    );
                    ussr_value_free(&filename);
                    free(input);
                    return USSR_EXEC_ERROR;
                }

                length = input == NULL ? 0 : strlen(input);

                if (length != 0 &&
                    fwrite(input, 1, length, file) != length)
                {
                    fclose(file);
                    ussr_value_free(&filename);
                    free(input);
                    return USSR_EXEC_ERROR;
                }

                fclose(file);
            }

            ussr_value_free(&filename);
        }
        else if (strcmp(control_command->name, "reverse") == 0)
        {
            /*
             * reverse() reverses the target command list before the
             * next chain(). It is deliberately an advanced-control
             * operation, not a normal system command.
             */
            ussr_command_t *previous = NULL;
            ussr_command_t *current = target->head;
            ussr_command_t *next;

            while (current != NULL)
            {
                next = current->next;
                current->next = previous;
                previous = current;
                current = next;
            }

            target->head = previous;

            target->tail = NULL;
            for (current = target->head;
                 current != NULL;
                 current = current->next)
                target->tail = current;
        }
        else
        {
            fprintf(
                stderr,
                "USSR: unknown advanced control command '%s'\n",
                control_command->name
            );
            free(input);
            return USSR_EXEC_ERROR;
        }
    }

    if (!chained)
    {
        fprintf(stderr, "USSR: advanced block contains no chain()\n");
        free(input);
        return USSR_EXEC_ERROR;
    }

    status_value = ussr_integer(status);

    if (ussr_set_variable(return_name, &status_value) != 0)
    {
        ussr_value_free(&status_value);
        free(input);
        return USSR_EXEC_ERROR;
    }

    ussr_value_free(&status_value);
    free(input);

    return 0;
}


static int
ussr_terminal_raw(void)
{
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;

    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode))
        return -1;

    mode &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
    mode |= ENABLE_PROCESSED_INPUT;
    if (!SetConsoleMode(h, mode))
        return -1;

    {
        HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD out_mode;

        if (out != INVALID_HANDLE_VALUE &&
            GetConsoleMode(out, &out_mode))
        {
            out_mode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
            SetConsoleMode(out, out_mode);
        }
    }

    return 0;
#else
    struct termios raw;

    if (tcgetattr(STDIN_FILENO, &raw) != 0)
        return -1;

    raw.c_lflag &= (tcflag_t)~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;

    return tcsetattr(STDIN_FILENO, TCSANOW, &raw);
#endif
}

static int
ussr_terminal_sane(void)
{
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;

    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode))
        return -1;

    mode |= ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT;
    if (!SetConsoleMode(h, mode))
        return -1;

    return 0;
#else
    struct termios sane;

    if (tcgetattr(STDIN_FILENO, &sane) != 0)
        return -1;

    sane.c_lflag |= (tcflag_t)(ICANON | ECHO);
    sane.c_cc[VMIN] = 1;
    sane.c_cc[VTIME] = 0;

    return tcsetattr(STDIN_FILENO, TCSANOW, &sane);
#endif
}

static int
ussr_terminal_getch(int *value)
{
    if (value == NULL)
        return -1;

#ifdef _WIN32
    {
        static int pending[2];
        static int pending_count = 0;
        int c;

        if (pending_count > 0)
        {
            *value = pending[0];
            pending[0] = pending[1];
            --pending_count;
            return 0;
        }

        c = _getch();

        if (c == 0 || c == 224)
        {
            int k = _getch();

            switch (k)
            {
                case 72:
                    pending[0] = 91;
                    pending[1] = 65;
                    pending_count = 2;
                    *value = 27;
                    return 0;
                case 80:
                    pending[0] = 91;
                    pending[1] = 66;
                    pending_count = 2;
                    *value = 27;
                    return 0;
                case 77:
                    pending[0] = 91;
                    pending[1] = 67;
                    pending_count = 2;
                    *value = 27;
                    return 0;
                case 75:
                    pending[0] = 91;
                    pending[1] = 68;
                    pending_count = 2;
                    *value = 27;
                    return 0;
                default:
                    *value = k;
                    return 0;
            }
        }

        *value = c;
        return 0;
    }
#else
    {
        unsigned char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);

        if (n == 1)
        {
            *value = (int)c;
            return 0;
        }

        *value = -1;
        return 0;
    }
#endif
}

int ussr_execute_command(
    const char *command_path,
    const char *command,
    const char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    ussr_value_t result;
    ussr_value_t assignment_value;
    int assignment_index = -1;
    int oop_status;
    size_t i;

    /* Phase 0 stores the path in the AST; execution semantics are unchanged. */
    (void)command_path;

    if (command == NULL)
        return -1;

    /*
     * Scheduler commands (async/await/process/load/sleep/yield/gc) are
     * only meaningful at the bytecode-VM boundary, where the scheduler
     * can suspend and resume the calling process. Inside the
     * tree-walking interpreter (advanced @[] control blocks) there is
     * no resumable VM state, so reject them with a clear message
     * instead of falling through to external command lookup.
     */
    if (strcmp(command, "async") == 0 ||
        strcmp(command, "await") == 0 ||
        strcmp(command, "process") == 0 ||
        strcmp(command, "load") == 0 ||
        strcmp(command, "sleep") == 0 ||
        strcmp(command, "yield") == 0 ||
        strcmp(command, "gc") == 0)
    {
        fprintf(
            stderr,
            "USSR: %s is only supported in bytecode context "
            "(not inside @[] blocks)\n",
            command
        );
        return -1;
    }

    if (strcmp(command, "@") == 0)
        return ussr_execute_advanced_control(
            return_name,
            arguments,
            argument_count
        );

    if (strcmp(command, "if") == 0)
        return ussr_execute_if(
            return_name,
            arguments,
            argument_count
        );

    if (strcmp(command, "while") == 0)
        return ussr_execute_while(
            return_name,
            arguments,
            argument_count
        );

    if (strcmp(command, "do") == 0)
        return ussr_execute_do_loop(
            return_name,
            arguments,
            argument_count
        );
		
    if (strcmp(command, "break") == 0 ||
        strcmp(command, "continue") == 0 ||
        strcmp(command, "return") == 0)
    {
        int status;

        if (return_name == NULL || argument_count != 1 ||
            arguments[0].type == USSR_ARGUMENT_COMMAND_LIST)
        {
            fprintf(
                stderr,
                "USSR: %s expects 1 value parameter\n",
                command
            );
            return USSR_EXEC_ERROR;
        }

        if (ussr_argument_evaluate(
                &arguments[0], &result) != 0)
            return USSR_EXEC_ERROR;

        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return USSR_EXEC_ERROR;
        }

        if (arguments[0].assignment)
        {
            if (ussr_hash_set(return_name, &result) != 0)
            {
                ussr_value_free(&result);
                return USSR_EXEC_ERROR;
            }
        }

        if (strcmp(command, "break") == 0)
            status = USSR_EXEC_BREAK;
        else if (strcmp(command, "continue") == 0)
            status = USSR_EXEC_CONTINUE;
        else
            status = USSR_EXEC_RETURN;

        ussr_value_free(&result);

        return status;
    }

    if (strcmp(command, "cd") == 0)
    {
        ussr_value_t path_value;

        if (return_name == NULL || argument_count != 1 ||
            ussr_argument_evaluate(&arguments[0], &path_value) != 0 ||
            path_value.type != USSR_STRING)
        {
            fprintf(stderr, "USSR: cd expects one string parameter\n");
            return -1;
        }

        if (chdir(path_value.data.string) != 0)
        {
            fprintf(stderr, "USSR: cd '%s': %s\n",
                    path_value.data.string, strerror(errno));
            ussr_value_free(&path_value);
            return -1;
        }

        ussr_value_free(&path_value);
        result = ussr_integer(0);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "get") == 0)
    {
        const ussr_value_t *source;

        if (return_name == NULL || argument_count != 1 ||
            arguments[0].type != USSR_ARGUMENT_EXPRESSION ||
            arguments[0].data.expression == NULL ||
            arguments[0].data.expression->type != USSR_EXPR_VARIABLE)
        {
            fprintf(stderr, "USSR: get expects one destination variable\n");
            return -1;
        }

        source = ussr_get_variable(return_name);
        if (source == NULL)
        {
            fprintf(stderr, "USSR: get source variable '%s' is undefined\n",
                    return_name);
            return -1;
        }

        if (ussr_set_variable(
                arguments[0].data.expression->data.variable,
                source) != 0)
            return -1;

        return 0;
    }

    if (strcmp(command, "random64") == 0)
    {
        if (return_name == NULL || argument_count != 0)
            return -1;
        result = ussr_integer((ussr_int_t)prng64_xrp32());
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "seed_random64") == 0)
    {
        if (return_name == NULL || argument_count != 1)
            return -1;
        if (ussr_argument_evaluate(&arguments[0], &result) != 0)
            return -1;
        if (result.type != USSR_INTEGER)
        {
            fprintf(stderr, "USSR: seed_random64 requires an integer seed\n");
            ussr_value_free(&result);
            return -1;
        }
        seed_xrp32((uint64_t)result.data.integer);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "time") == 0)
    {
        if (return_name == NULL || argument_count != 0)
            return -1;
        result = ussr_integer((ussr_int_t)time(NULL));
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "writefile") == 0)
    {
        ussr_value_t path_value;
        ussr_value_t data_value;
        FILE *fp;
        size_t length;

        if (return_name == NULL || argument_count != 2 ||
            ussr_argument_evaluate(&arguments[0], &path_value) != 0 ||
            ussr_argument_evaluate(&arguments[1], &data_value) != 0)
        {
            return -1;
        }

        if (path_value.type != USSR_STRING ||
            data_value.type != USSR_STRING)
        {
            ussr_value_free(&path_value);
            ussr_value_free(&data_value);
            return -1;
        }

        fp = fopen(path_value.data.string, "wb");
        if (fp == NULL)
        {
            fprintf(
                stderr,
                "USSR: cannot write '%s': %s\n",
                path_value.data.string,
                strerror(errno)
            );
            ussr_value_free(&path_value);
            ussr_value_free(&data_value);
            return -1;
        }

        length = strlen(data_value.data.string);
        if (length != 0 &&
            fwrite(data_value.data.string, 1, length, fp) != length)
        {
            fclose(fp);
            ussr_value_free(&path_value);
            ussr_value_free(&data_value);
            return -1;
        }

        if (fclose(fp) != 0)
        {
            ussr_value_free(&path_value);
            ussr_value_free(&data_value);
            return -1;
        }

        ussr_value_free(&path_value);
        ussr_value_free(&data_value);

        result = ussr_integer(0);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "file_exists") == 0)
    {
#ifdef _WIN32
        /* the 64-bit stat: plain stat fails (EOVERFLOW) on files of 2 GB
           and more, such as disk images */
        struct _stat64 st;
#else
        struct stat st;
#endif
        ussr_value_t path_value;
        int exists;

        if (return_name == NULL || argument_count != 1 ||
            ussr_argument_evaluate(&arguments[0], &path_value) != 0 ||
            path_value.type != USSR_STRING)
        {
            return -1;
        }

#ifdef _WIN32
        exists = _stat64(path_value.data.string, &st) == 0;
#else
        exists = stat(path_value.data.string, &st) == 0;
#endif
        ussr_value_free(&path_value);

        result = ussr_boolean(exists);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "terminal_escape") == 0)
    {
        char escape[2];

        if (return_name == NULL || argument_count != 0)
            return -1;

        escape[0] = 27;
        escape[1] = '\0';
        result = ussr_string(escape);

        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "terminal_raw") == 0)
    {
        if (return_name == NULL || argument_count != 0)
            return -1;

        result = ussr_integer(ussr_terminal_raw() == 0 ? 0 : -1);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "terminal_sane") == 0)
    {
        if (return_name == NULL || argument_count != 0)
            return -1;

        result = ussr_integer(ussr_terminal_sane() == 0 ? 0 : -1);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "terminal_size") == 0)
    {
        char buffer[64];

        if (return_name == NULL || argument_count != 0)
            return -1;

#ifdef _WIN32
        {
            HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
            CONSOLE_SCREEN_BUFFER_INFO info;

            if (out == INVALID_HANDLE_VALUE ||
                !GetConsoleScreenBufferInfo(out, &info))
                return -1;

            snprintf(
                buffer,
                sizeof(buffer),
                "%d %d",
                (int)(info.srWindow.Bottom - info.srWindow.Top + 1),
                (int)(info.srWindow.Right - info.srWindow.Left + 1)
            );
        }
#else
        {
            struct winsize ws;

            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0)
                return -1;

            snprintf(
                buffer,
                sizeof(buffer),
                "%u %u",
                (unsigned)ws.ws_row,
                (unsigned)ws.ws_col
            );
        }
#endif
        result = ussr_string(buffer);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "terminal_getch") == 0)
    {
        int c;

        if (return_name == NULL || argument_count != 0)
            return -1;

        if (ussr_terminal_getch(&c) != 0)
            return -1;

        result = ussr_integer((ussr_int_t)c);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (strcmp(command, "scan") == 0)
    {
        if (return_name == NULL || argument_count < 2 ||
            arguments[0].type != USSR_ARGUMENT_VALUE ||
            arguments[0].data.value.type != USSR_STRING)
            return -1;
        if (ussr_execute_scan(
                arguments[0].data.value.data.string,
                (ussr_command_t *)(&(ussr_command_t){
                    .name = (char *)command,
                    .return_name = (char *)return_name,
                    .arguments = arguments,
                    .argument_count = argument_count,
                    .next = NULL
                })) != 0)
            return -1;
        result = ussr_boolean(1);
        if (ussr_set_variable(return_name, &result) != 0)
        {
            ussr_value_free(&result);
            return -1;
        }
        ussr_value_free(&result);
        return 0;
    }

    if (return_name == NULL)
        return -1;

    /*
     * A ! marker makes the marked argument an explicit hash write.
     * The command executes normally; after it succeeds, the marked
     * argument's value is stored under return_name.
     */
    for (i = 0; i < argument_count; ++i)
    {
        if (arguments[i].assignment)
        {
            if (assignment_index >= 0)
            {
                fprintf(
                    stderr,
                    "USSR: a command may have only one ! assignment\n"
                );
                return -1;
            }

            assignment_index = (int)i;
        }
    }

    result = ussr_null();
	
    if (strcmp(command, "eval") == 0)
    {
        int execute_result;

        execute_result = ussr_execute_eval(
            return_name,
            arguments,
            argument_count
        );

        if (execute_result != 0)
            return execute_result;

        if (assignment_index >= 0)
        {
            if (ussr_argument_evaluate(
                    &arguments[assignment_index],
                    &assignment_value) != 0)
                return -1;

            if (ussr_hash_set(
                    return_name,
                    &assignment_value) != 0)
            {
                ussr_value_free(&assignment_value);
                return -1;
            }

            ussr_value_free(&assignment_value);
        }

        return 0;
    }
	if (strcmp(command, "finv_sqrt") == 0)
	{
		ussr_value_t argument_value;
		double value;

		if (argument_count != 1)
		{
			fprintf(
				stderr,
				"USSR: finv_sqrt expects 1 parameter\n"
			);
			return -1;
		}

		if (ussr_argument_evaluate(
				&arguments[0],
				&argument_value) != 0)
			return -1;

		if (!ussr_is_numeric(&argument_value))
		{
			fprintf(
				stderr,
				"USSR: finv_sqrt requires a numeric parameter\n"
			);
			ussr_value_free(&argument_value);
			return -1;
		}

		if (ussr_fast_inverse_sqrt(
				ussr_to_real(&argument_value),
				&value
			) != 0)
		{
			fprintf(
				stderr,
				"USSR: finv_sqrt requires a positive finite number\n"
			);
			ussr_value_free(&argument_value);
			return -1;
		}

		ussr_value_free(&argument_value);

		result = ussr_real(value);
	}
	else if (strcmp(command, "set") == 0)
	{
        if (argument_count != 1)
        {
            fprintf(stderr, "USSR: set expects 1 parameter\n");
            return -1;
        }

        if (ussr_argument_evaluate(
                &arguments[0],
                &result) != 0)
            return -1;
    }
    else if (strcmp(command, "print") == 0)
    {
        if (argument_count != 1)
        {
            fprintf(stderr, "USSR: print expects 1 parameter\n");
            return -1;
        }

        if (ussr_argument_evaluate(
                &arguments[0],
                &result) != 0)
            return -1;

        ussr_print_value(&result);
    }
    else if (strcmp(command, "add") == 0)
    {
        ussr_value_t a;
        ussr_value_t b;

        if (argument_count != 2)
        {
            fprintf(stderr, "USSR: add expects 2 parameters\n");
            return -1;
        }

        if (ussr_argument_evaluate(
                &arguments[0], &a) != 0)
            return -1;

        if (ussr_argument_evaluate(
                &arguments[1], &b) != 0)
        {
            ussr_value_free(&a);
            return -1;
        }

        if (!ussr_is_numeric(&a) ||
            !ussr_is_numeric(&b))
        {
            fprintf(
                stderr,
                "USSR: add requires numeric parameters\n"
            );
            ussr_value_free(&a);
            ussr_value_free(&b);
            return -1;
        }

        if (a.type == USSR_INTEGER &&
            b.type == USSR_INTEGER)
        {
            result = ussr_integer(
                a.data.integer + b.data.integer
            );
        }
        else
        {
            result = ussr_real(
                ussr_to_real(&a) +
                ussr_to_real(&b)
            );
        }

        ussr_value_free(&a);
        ussr_value_free(&b);
    }
	else if (strcmp(command, "concat") == 0)
    {
        ussr_value_t *values;
        size_t total_length = 0;
        char *string;
        char *cursor;

        if (argument_count < 2)
        {
            fprintf(
                stderr,
                "USSR: concat expects at least 2 parameters\n"
            );
            return -1;
        }

        values = calloc(argument_count, sizeof(*values));

        if (values == NULL)
            return -1;

        for (i = 0; i < argument_count; ++i)
        {
            if (ussr_argument_evaluate(
                    &arguments[i],
                    &values[i]) != 0)
            {
                size_t j;

                for (j = 0; j < i; ++j)
                    ussr_value_free(&values[j]);

                free(values);
                return -1;
            }

            if (values[i].type != USSR_STRING)
            {
                fprintf(
                    stderr,
                    "USSR: concat requires string parameters\n"
                );

                for (size_t j = 0; j <= i; ++j)
                    ussr_value_free(&values[j]);

                free(values);
                return -1;
            }

            if (total_length >
                SIZE_MAX - strlen(values[i].data.string) - 1)
            {
                fprintf(
                    stderr,
                    "USSR: concat result is too large\n"
                );

                for (size_t j = 0; j <= i; ++j)
                    ussr_value_free(&values[j]);

                free(values);
                return -1;
            }

            total_length += strlen(values[i].data.string);
        }

        string = ussr_text_alloc(total_length);

        if (string == NULL)
        {
            for (i = 0; i < argument_count; ++i)
                ussr_value_free(&values[i]);

            free(values);
            return -1;
        }

        cursor = string;

        for (i = 0; i < argument_count; ++i)
        {
            size_t length = strlen(values[i].data.string);

            memcpy(cursor, values[i].data.string, length);
            cursor += length;
            ussr_value_free(&values[i]);
        }

        *cursor = '\0';
        free(values);

        result.type = USSR_STRING;
        result.data.string = string;
    }
    else if ((oop_status = ussr_oop_dispatch(
                  command, return_name, arguments, argument_count, &result
              )) != 0)
    {
        if (oop_status < 0)
        {
            ussr_value_free(&assignment_value);
            return -1;
        }
        /* oop_status > 0: `result` is set and falls through to the
         * shared bottom code below (ussr_set_variable(return_name,
         * &result), the `!`-assignment handling, etc.) */
    }
    else if (ussr_is_user_definition(command))
    {
        int execute_result;

        execute_result = ussr_execute_user_definition(
            command,
            return_name,
            arguments,
            argument_count
        );

        if (execute_result != 0)
        {
            ussr_value_free(&assignment_value);
            return execute_result;
        }

        if (assignment_index >= 0)
        {
            if (ussr_argument_evaluate(
                    &arguments[assignment_index],
                    &assignment_value) != 0)
                return -1;

            if (ussr_hash_set(
                    return_name,
                    &assignment_value) != 0)
            {
                ussr_value_free(&assignment_value);
                return -1;
            }

            ussr_value_free(&assignment_value);
        }

        return 0;
    }
    else
    {
        int execute_result;

        execute_result = ussr_execute_external(
            command,
            return_name,
            arguments,
            argument_count
        );

        if (execute_result != 0)
        {
            ussr_value_free(&assignment_value);
            return execute_result;
        }

        if (assignment_index >= 0)
        {
            if (ussr_argument_evaluate(
                    &arguments[assignment_index],
                    &assignment_value) != 0)
                return -1;

            if (ussr_hash_set(
                    return_name,
                    &assignment_value) != 0)
            {
                ussr_value_free(&assignment_value);
                return -1;
            }

            ussr_value_free(&assignment_value);
        }

        return 0;
    }

    if (ussr_set_variable(return_name, &result) != 0)
    {
        ussr_value_free(&result);
        return -1;
    }

    ussr_value_free(&result);

    if (assignment_index >= 0)
    {
        if (ussr_argument_evaluate(
                &arguments[assignment_index],
                &assignment_value) != 0)
            return -1;

        if (ussr_hash_set(return_name, &assignment_value) != 0)
        {
            ussr_value_free(&assignment_value);
            return -1;
        }

        ussr_value_free(&assignment_value);
    }

    /*
     * Arguments belong to the command tree and are freed when
     * the complete command tree is destroyed. Do not free them here.
     */
    (void)i;

    return 0;
}

ussr_command_list_t *
ussr_command_list_create(void)
{
    ussr_command_list_t *list;

    list = calloc(1, sizeof(*list));

    return list;
}

ussr_command_t *
ussr_command_create(
    char *path,
    char *name,
    char *return_name,
    ussr_argument_t *arguments,
    size_t argument_count
)
{
    ussr_command_t *command;

    command = calloc(1, sizeof(*command));

    if (command == NULL)
        return NULL;

    command->path = path;
    command->name = name;
    command->return_name = return_name;
    command->arguments = arguments;
    command->argument_count = argument_count;

    return command;
}

int ussr_command_list_append(
    ussr_command_list_t *list,
    ussr_command_t *command
)
{
    if (list == NULL || command == NULL)
        return -1;

    command->next = NULL;

    if (list->tail == NULL)
    {
        list->head = command;
        list->tail = command;
    }
    else
    {
        list->tail->next = command;
        list->tail = command;
    }

    return 0;
}

void ussr_expression_free(ussr_expression_t *expression)
{
    if (expression == NULL)
        return;

    switch (expression->type)
    {
        case USSR_EXPR_VALUE:
            ussr_value_free(&expression->data.value);
            break;

        case USSR_EXPR_VARIABLE:
            free(expression->data.variable);
            break;

        case USSR_EXPR_BINARY:
            ussr_expression_free(
                expression->data.binary.left
            );
            ussr_expression_free(
                expression->data.binary.right
            );
            break;

        case USSR_EXPR_UNARY:
            ussr_expression_free(
                expression->data.unary.operand
            );
            break;
    }

    free(expression);
}

static void ussr_argument_free(ussr_argument_t *argument)
{
    if (argument == NULL)
        return;

    if (argument->type == USSR_ARGUMENT_VALUE)
    {
        ussr_value_free(&argument->data.value);
    }
    else if (argument->type == USSR_ARGUMENT_EXPRESSION ||
             argument->type == USSR_ARGUMENT_LOOKUP)
    {
        ussr_expression_free(argument->data.expression);
    }
    else if (argument->type == USSR_ARGUMENT_COMMAND_LIST ||
             argument->type == USSR_ARGUMENT_ADVANCED_LIST)
    {
        ussr_command_list_free(argument->data.command_list);
    }
    else if (argument->type == USSR_ARGUMENT_UNO_LITERAL)
    {
        free(argument->data.uno_text);
    }

    argument->type = USSR_ARGUMENT_VALUE;
    argument->data.value = ussr_null();
}

void ussr_command_list_free(ussr_command_list_t *list)
{
    ussr_command_t *command;
    ussr_command_t *next;
    size_t i;

    if (list == NULL)
        return;

    command = list->head;

    while (command != NULL)
    {
        next = command->next;

        free(command->path);
        free(command->name);
        free(command->return_name);

        for (i = 0; i < command->argument_count; ++i)
            ussr_argument_free(&command->arguments[i]);

        free(command->arguments);
        free(command);

        command = next;
    }

    free(list);
}

int ussr_execute_program(ussr_command_list_t *program)
{
    return ussr_execute_list(program);
}
