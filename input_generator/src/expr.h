/*
 * A small infix expression parser and evaluator.
 *
 * The original generator went through a hand-rolled infix-to-postfix stack
 * pass that could not handle unary minus, nested function calls or more
 * than one variable.  This is a straightforward recursive descent parser
 * over the usual grammar:
 *
 *   expression := term (('+' | '-') term)*
 *   term       := unary (('*' | '/' | '%') unary)*
 *   unary      := ('+' | '-') unary | power
 *   power      := primary ('^' unary)?        -- right associative
 *   primary    := number | name | name '(' args ')' | '(' expression ')'
 *
 * Variable names are discovered in order of first appearance, so
 * "a * b + a" has variables [a, b].
 */
#ifndef EXPR_H
#define EXPR_H

#include <stddef.h>

#define EXPR_MAX_VARS 16
#define EXPR_ERRLEN 160

typedef struct ExprNode ExprNode;

typedef struct {
	ExprNode *root;
	char *var_names[EXPR_MAX_VARS];
	int n_vars;
} Expr;

/*
 * Parses `text`. Returns 0 on success; on failure returns -1 and writes a
 * human readable message (including the offending column) into `err`.
 */
int expr_parse(Expr *expr, const char *text, char *err, size_t errlen);

void expr_free(Expr *expr);

/* `vars` must hold expr->n_vars values, indexed as in expr->var_names. */
double expr_eval(const Expr *expr, const double *vars);

/* Index of `name`, or -1 when the expression does not use it. */
int expr_var_index(const Expr *expr, const char *name);

/* Canonical, fully parenthesised rendering; caller frees. */
char *expr_to_string(const Expr *expr);

#endif /* EXPR_H */
