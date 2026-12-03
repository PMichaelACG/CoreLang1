#include "semantic.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct SemanticScope {
    SemanticScope *parent;
    size_t id;
};

static bool is(const AstNode *n, const char *kind)
{ return n && strcmp(n->kind, kind) == 0; }

static AstNode *child(AstNode *n, const char *role)
{
    for (AstNode *c = n->first_child; c; c = c->next_sibling)
        if (strcmp(c->role, role) == 0) return c;
    return NULL;
}

static void report(SemanticState *s, AstNode *n, const char *category, const char *name)
{
    ++s->result.errors;
    n->inferred_type = TYPE_ERROR;
    fprintf(s->diagnostics, "SEMANTIC_%s %s\n", category, name ? name : "");
}

SemanticScope *semantic_enter_scope(SemanticState *s)
{
    if (!s->enabled) return NULL;
    if (s->next_scope == SIZE_MAX) { s->internal_error = 1; return NULL; }
    SemanticScope *scope = malloc(sizeof *scope);
    if (!scope) { s->internal_error = 1; return NULL; }
    *scope = (SemanticScope){s->scope, s->next_scope++};
    s->scope = scope;
    if (s->trace) fprintf(s->trace, "SEM_TRACE enter S%zu\n", scope->id);
    return scope;
}

bool semantic_begin(SemanticState *s, int enabled, FILE *diagnostics, FILE *trace)
{
    s->enabled = enabled;
    s->diagnostics = diagnostics;
    s->trace = trace;
    if (!enabled) return true;
    if (!diagnostics) { s->internal_error = 1; return false; }
    return semantic_enter_scope(s) != NULL; /* Global S0. */
}

void semantic_leave_scope(SemanticState *s, SemanticScope *guard)
{
    if (!s->enabled || !guard) return;
    if (s->scope != guard) { s->internal_error = 1; return; }
    if (s->trace) fprintf(s->trace, "SEM_TRACE leave S%zu\n", guard->id);
    s->scope = guard->parent;
    free(guard);
}

void semantic_close_block(SemanticState *s, SemanticScope *guard, AstNode *block)
{
    if (!s->enabled) return;
    if (!guard || !block) { s->internal_error = 1; return; }
    block->scope_id = guard->id;
    semantic_leave_scope(s, guard);
}

static const Symbol *lookup_current(const SemanticState *s,
                                    const SemanticScope *scope, const char *name)
{
    for (size_t i = s->result.count; i > 0; --i) {
        const Symbol *item = &s->result.symbols[i - 1];
        if (item->scope_id == scope->id && strcmp(item->name, name) == 0)
            return item;
    }
    return NULL;
}

static const Symbol *lookup(const SemanticState *s, const char *name)
{
    for (const SemanticScope *scope = s->scope; scope; scope = scope->parent) {
        const Symbol *found = lookup_current(s, scope, name);
        if (found) return found;
        /* Functions cannot capture variables from the implicit main scope. */
        if (s->current_function && scope->id == s->current_function->scope_id) break;
    }
    return NULL;
}

static bool insert(SemanticState *s, AstNode *decl, AstNode *name, Type t)
{
    SemanticResult *r = &s->result;
    if (r->count == r->capacity) {
        if (r->capacity > SIZE_MAX / 2 / sizeof(Symbol)) return false;
        size_t cap = r->capacity ? r->capacity * 2 : 8;
        Symbol *items = realloc(r->symbols, cap * sizeof *items);
        if (!items) return false;
        r->symbols = items;
        r->capacity = cap;
    }
    r->symbols[r->count++] = (Symbol){name->text, t, decl, s->scope->id, s->current_function};
    decl->scope_id = s->scope->id;
    name->binding = decl;
    name->inferred_type = decl->inferred_type = t;
    if (s->trace)
        fprintf(s->trace, "SEM_TRACE declare %s -> n%zu in S%zu\n",
                name->text, decl->id, decl->scope_id);
    return true;
}

static const FunctionSymbol *lookup_function(const SemanticState *s, const char *name)
{
    for (size_t i = 0; i < s->function_count; ++i)
        if (strcmp(s->functions[i].name, name) == 0) return &s->functions[i];
    return NULL;
}

void semantic_open_function(SemanticState *s, AstNode *function)
{
    if (!s->enabled) return;
    if (!is(function, "Function") || !function->text || !s->scope ||
        s->scope->id != 0 || s->current_function) {
        s->internal_error = 1; return;
    }
    function->inferred_type = TYPE_INT;
    if (strcmp(function->text, "main") == 0)
        report(s, function, "RESERVED_FUNCTION", function->text);
    else if (lookup_function(s, function->text))
        report(s, function, "DUPLICATE_FUNCTION", function->text);
    SemanticScope *scope = semantic_enter_scope(s);
    if (!scope) return;
    function->scope_id = scope->id;
    s->current_function = function;
    AstNode *parameters = child(function, "parameters");
    if (!parameters) { s->internal_error = 1; return; }
    for (AstNode *p = parameters->first_child; p; p = p->next_sibling) {
        AstNode *name = child(p, "name");
        if (!is(p, "Parameter") || !name) { s->internal_error = 1; return; }
        if (lookup_current(s, s->scope, name->text))
            report(s, p, "DUPLICATE_PARAMETER", name->text);
        else if (!insert(s, p, name, TYPE_INT)) { s->internal_error = 1; return; }
    }
    if (s->trace) fprintf(s->trace, "SEM_TRACE begin function %s in S%zu\n",
                          function->text, function->scope_id);
}

void semantic_abort_function(SemanticState *s, AstNode *function)
{
    if (!s->enabled || s->current_function != function) return;
    /* Inner block guards are normally discarded before the function opener. */
    while (s->scope && s->scope->id != function->scope_id)
        semantic_leave_scope(s, s->scope);
    if (s->scope) semantic_leave_scope(s, s->scope);
    else s->internal_error = 1;
    s->current_function = NULL;
}

void semantic_close_function(SemanticState *s, AstNode *function)
{
    if (!s->enabled) return;
    if (s->current_function != function || !s->scope ||
        s->scope->id != function->scope_id) { s->internal_error = 1; return; }
    AstNode *body = child(function, "body");
    if (!body) { s->internal_error = 1; return; }
    body->scope_id = function->scope_id;
    size_t arity = 0;
    for (AstNode *p = child(function, "parameters")->first_child; p; p = p->next_sibling)
        ++arity;
    semantic_abort_function(s, function);
    if (function->inferred_type == TYPE_ERROR) return;
    if (s->function_count == s->function_capacity) {
        if (s->function_capacity > SIZE_MAX / 2 / sizeof(FunctionSymbol)) {
            s->internal_error = 1; return;
        }
        size_t capacity = s->function_capacity ? s->function_capacity * 2 : 8;
        FunctionSymbol *items = realloc(s->functions, capacity * sizeof *items);
        if (!items) { s->internal_error = 1; return; }
        s->functions = items;
        s->function_capacity = capacity;
    }
    s->functions[s->function_count++] = (FunctionSymbol){function->text, function, arity};
    if (s->trace) fprintf(s->trace, "SEM_TRACE register function %s/%zu -> n%zu\n",
                          function->text, arity, function->id);
}

static bool comparison(const char *op)
{
    return strcmp(op, "==") == 0 || strcmp(op, "!=") == 0 ||
           strcmp(op, "<") == 0 || strcmp(op, "<=") == 0 ||
           strcmp(op, ">") == 0 || strcmp(op, ">=") == 0;
}

static Type ready(SemanticState *s, AstNode *n)
{
    if (!n || n->inferred_type == TYPE_UNKNOWN) {
        s->internal_error = 1; /* A missing or incorrectly scheduled action. */
        return TYPE_ERROR;
    }
    return n->inferred_type;
}

void semantic_expression(SemanticState *s, AstNode *n)
{
    if (!s->enabled) return;
    if (!n || !s->scope) { s->internal_error = 1; return; }
    Type t = TYPE_ERROR;
    if (is(n, "Integer")) t = TYPE_INT;
    else if (is(n, "String")) t = TYPE_STRING;
    else if (is(n, "Identifier")) {
        const Symbol *found = lookup(s, n->text);
        if (!found) report(s, n, "UNDECLARED", n->text);
        else {
            n->binding = found->declaration;
            t = found->type;
            if (s->trace)
                fprintf(s->trace, "SEM_TRACE lookup %s in S%zu -> n%zu (S%zu)\n",
                        n->text, s->scope->id, found->declaration->id, found->scope_id);
        }
    } else if (is(n, "Call")) {
        AstNode *arguments = child(n, "arguments");
        if (!arguments || !n->text) { s->internal_error = 1; return; }
        const FunctionSymbol *function = lookup_function(s, n->text);
        size_t arity = 0;
        bool valid = true;
        for (AstNode *a = arguments->first_child; a; a = a->next_sibling) {
            Type argument_type = ready(s, a);
            if (argument_type != TYPE_INT) {
                if (argument_type != TYPE_ERROR) report(s, n, "ARGUMENT_TYPE", n->text);
                valid = false;
            }
            ++arity;
        }
        if (s->current_function && strcmp(n->text, s->current_function->text) == 0)
            report(s, n, "RECURSION", n->text);
        else if (!function) report(s, n, "UNDECLARED_FUNCTION", n->text);
        else if (arity != function->arity) report(s, n, "ARITY", n->text);
        else if (valid) {
            n->binding = function->declaration;
            t = TYPE_INT;
            if (s->trace) fprintf(s->trace, "SEM_TRACE call %s/%zu -> n%zu\n",
                                  n->text, arity, function->declaration->id);
        }
    } else if (is(n, "Unary")) {
        Type operand = ready(s, child(n, "operand"));
        if (operand == TYPE_INT) t = TYPE_INT;
        else if (operand != TYPE_ERROR) report(s, n, "TYPE", n->text);
    } else if (is(n, "Binary")) {
        Type left = ready(s, child(n, "left"));
        Type right = ready(s, child(n, "right"));
        if (left == TYPE_INT && right == TYPE_INT)
            t = comparison(n->text) ? TYPE_BOOL : TYPE_INT;
        else if (left != TYPE_ERROR && right != TYPE_ERROR)
            report(s, n, "TYPE", n->text);
    } else s->internal_error = 1;
    n->inferred_type = t;
    if (s->trace)
        fprintf(s->trace, "SEM_TRACE %s n%zu -> %s (S%zu)\n",
                n->kind, n->id, semantic_type_name(t), s->scope->id);
}

void semantic_statement(SemanticState *s, AstNode *n)
{
    if (!s->enabled) return;
    if (!n || !s->scope) { s->internal_error = 1; return; }
    if (is(n, "Declaration")) {
        AstNode *name = child(n, "name");
        AstNode *init = child(n, "initializer");
        Type t = !init && n->text && strcmp(n->text, "int") == 0
                   ? TYPE_INT : ready(s, init);
        if (!name) { s->internal_error = 1; return; }
        /* The initializer was checked before this declaration exists. */
        if (lookup_current(s, s->scope, name->text))
            report(s, n, "DUPLICATE", name->text);
        else if (t == TYPE_INT) {
            if (!insert(s, n, name, t)) s->internal_error = 1;
        } else if (t != TYPE_ERROR) report(s, n, "TYPE", name->text);
    } else if (is(n, "Assign")) {
        AstNode *target = child(n, "target");
        /* Target IDENTIFIER is not reduced as primary; resolve it here. */
        semantic_expression(s, target);
        Type a = ready(s, target), b = ready(s, child(n, "value"));
        if (a != TYPE_ERROR && b != TYPE_ERROR &&
            (a != TYPE_INT || b != TYPE_INT)) report(s, n, "TYPE", "assignment");
    } else if (is(n, "Print")) {
        Type t = ready(s, child(n, "value"));
        if (t != TYPE_ERROR && t != TYPE_INT && t != TYPE_STRING)
            report(s, n, "TYPE", "print");
    } else if (is(n, "Return")) {
        Type t = ready(s, child(n, "value"));
        if (!s->current_function) report(s, n, "RETURN_CONTEXT", "return");
        else if (t == TYPE_INT) n->inferred_type = TYPE_INT;
        else if (t != TYPE_ERROR) report(s, n, "RETURN_TYPE", s->current_function->text);
        else n->inferred_type = TYPE_ERROR;
    } else if (is(n, "If") || is(n, "While") || is(n, "For")) {
        Type t = ready(s, child(n, "condition"));
        if (t != TYPE_BOOL && t != TYPE_ERROR) report(s, n, "TYPE", "condition");
        /* Header assignments and all bodies were checked by earlier actions.
         * In a For, header checks precede the body. Do not execute or revisit. */
    } else s->internal_error = 1;
    if (s->trace) fprintf(s->trace, "SEM_TRACE checked %s n%zu\n", n->kind, n->id);
}

int semantic_status(SemanticState *s, int completed)
{
    if (!s->enabled) return 0;
    if (completed && (!s->scope || s->scope->id != 0 || s->current_function)) s->internal_error = 1;
    if (s->internal_error || (s->diagnostics && ferror(s->diagnostics)) ||
        (s->trace && ferror(s->trace))) return 2;
    return s->result.errors ? 1 : 0;
}

void semantic_destroy(SemanticState *s)
{
    if (!s) return;
    while (s->scope) semantic_leave_scope(s, s->scope);
    free(s->result.symbols);
    free(s->functions);
    *s = (SemanticState){0};
}

const char *semantic_type_name(Type t)
{
    switch (t) {
    case TYPE_INT: return "Int";
    case TYPE_BOOL: return "Bool";
    case TYPE_STRING: return "String";
    case TYPE_ERROR: return "Error";
    default: return "Unknown";
    }
}
