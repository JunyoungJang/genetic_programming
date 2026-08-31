#include "expr.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
	NODE_NUMBER,
	NODE_VARIABLE,
	NODE_UNARY,
	NODE_BINARY,
	NODE_CALL
} NodeKind;

struct ExprNode {
	NodeKind kind;
	double number;
	int index; /* variable index, or builtin index for NODE_CALL */
	char op;   /* '+', '-', '*', '/', '%', '^' */
	ExprNode *lhs;
	ExprNode *rhs;
};

typedef struct {
	const char *name;
	int arity;
	double (*fn1)(double);
	double (*fn2)(double, double);
} Builtin;

static double b_min(double a, double b) { return a < b ? a : b; }
static double b_max(double a, double b) { return a > b ? a : b; }

static const Builtin BUILTINS[] = {
	{ "sin",   1, sin,   NULL },
	{ "cos",   1, cos,   NULL },
	{ "tan",   1, tan,   NULL },
	{ "asin",  1, asin,  NULL },
	{ "acos",  1, acos,  NULL },
	{ "atan",  1, atan,  NULL },
	{ "sinh",  1, sinh,  NULL },
	{ "cosh",  1, cosh,  NULL },
	{ "tanh",  1, tanh,  NULL },
	{ "exp",   1, exp,   NULL },
	{ "log",   1, log,   NULL },
	{ "log10", 1, log10, NULL },
	{ "sqrt",  1, sqrt,  NULL },
	{ "abs",   1, fabs,  NULL },
	{ "floor", 1, floor, NULL },
	{ "ceil",  1, ceil,  NULL },
	{ "round", 1, round, NULL },
	{ "pow",   2, NULL,  pow },
	{ "min",   2, NULL,  b_min },
	{ "max",   2, NULL,  b_max },
	{ "atan2", 2, NULL,  atan2 },
};

#define N_BUILTINS ((int)(sizeof(BUILTINS) / sizeof(BUILTINS[0])))

typedef struct {
	const char *text;
	const char *cursor;
	Expr *expr;
	char *err;
	size_t errlen;
	int failed;
} Parser;

static ExprNode *parse_expression(Parser *p);

static void *
xmalloc(size_t bytes)
{
	void *ptr = malloc(bytes);

	if (ptr == NULL) {
		fputs("expr: out of memory\n", stderr);
		exit(EXIT_FAILURE);
	}
	return ptr;
}

static void
node_free(ExprNode *node)
{
	if (node == NULL)
		return;
	node_free(node->lhs);
	node_free(node->rhs);
	free(node);
}

static ExprNode *
node_new(NodeKind kind)
{
	ExprNode *node = xmalloc(sizeof(*node));

	node->kind = kind;
	node->number = 0.0;
	node->index = 0;
	node->op = '\0';
	node->lhs = NULL;
	node->rhs = NULL;
	return node;
}

static void
fail(Parser *p, const char *message)
{
	if (p->failed)
		return;
	p->failed = 1;
	snprintf(p->err, p->errlen, "column %d: %s",
	         (int)(p->cursor - p->text) + 1, message);
}

static void
skip_space(Parser *p)
{
	while (isspace((unsigned char)*p->cursor))
		p->cursor++;
}

static int
accept(Parser *p, char c)
{
	skip_space(p);
	if (*p->cursor == c) {
		p->cursor++;
		return 1;
	}
	return 0;
}

static int
peek(Parser *p)
{
	skip_space(p);
	return (unsigned char)*p->cursor;
}

static int
builtin_lookup(const char *name)
{
	int i;

	for (i = 0; i < N_BUILTINS; i++) {
		if (strcmp(BUILTINS[i].name, name) == 0)
			return i;
	}
	return -1;
}

static int
var_register(Parser *p, const char *name)
{
	Expr *expr = p->expr;
	int i;

	for (i = 0; i < expr->n_vars; i++) {
		if (strcmp(expr->var_names[i], name) == 0)
			return i;
	}
	if (expr->n_vars == EXPR_MAX_VARS) {
		fail(p, "too many distinct variables");
		return -1;
	}

	expr->var_names[expr->n_vars] = xmalloc(strlen(name) + 1);
	strcpy(expr->var_names[expr->n_vars], name);
	return expr->n_vars++;
}

static ExprNode *
parse_primary(Parser *p)
{
	int c = peek(p);

	if (p->failed)
		return NULL;

	if (c == '(') {
		ExprNode *inner;

		p->cursor++;
		inner = parse_expression(p);
		if (p->failed) {
			node_free(inner);
			return NULL;
		}
		if (!accept(p, ')')) {
			fail(p, "expected ')'");
			node_free(inner);
			return NULL;
		}
		return inner;
	}

	if (isdigit(c) || (c == '.' && isdigit((unsigned char)p->cursor[1]))) {
		char *end = NULL;
		ExprNode *node = node_new(NODE_NUMBER);

		node->number = strtod(p->cursor, &end);
		p->cursor = end;
		return node;
	}

	if (isalpha(c) || c == '_') {
		char name[64];
		size_t len = 0;
		int builtin;

		while ((isalnum((unsigned char)*p->cursor) || *p->cursor == '_') &&
		       len + 1 < sizeof(name))
			name[len++] = *p->cursor++;
		name[len] = '\0';

		if (strcmp(name, "pi") == 0) {
			ExprNode *node = node_new(NODE_NUMBER);

			node->number = 3.14159265358979323846;
			return node;
		}
		if (strcmp(name, "e") == 0 && peek(p) != '(') {
			ExprNode *node = node_new(NODE_NUMBER);

			node->number = 2.71828182845904523536;
			return node;
		}

		builtin = builtin_lookup(name);
		if (builtin >= 0) {
			ExprNode *node;

			if (!accept(p, '(')) {
				fail(p, "expected '(' after a function name");
				return NULL;
			}
			node = node_new(NODE_CALL);
			node->index = builtin;
			node->lhs = parse_expression(p);
			if (BUILTINS[builtin].arity == 2) {
				if (!accept(p, ',')) {
					fail(p, "this function takes two arguments");
					node_free(node);
					return NULL;
				}
				node->rhs = parse_expression(p);
			}
			if (!accept(p, ')')) {
				fail(p, "expected ')'");
				node_free(node);
				return NULL;
			}
			return node;
		}

		if (peek(p) == '(') {
			fail(p, "unknown function");
			return NULL;
		}

		{
			ExprNode *node = node_new(NODE_VARIABLE);

			node->index = var_register(p, name);
			if (node->index < 0) {
				node_free(node);
				return NULL;
			}
			return node;
		}
	}

	fail(p, c == '\0' ? "unexpected end of expression" : "unexpected character");
	return NULL;
}

static ExprNode *parse_unary(Parser *p);

static ExprNode *
parse_power(Parser *p)
{
	ExprNode *base = parse_primary(p);

	if (p->failed)
		return base;

	if (accept(p, '^')) {
		ExprNode *node = node_new(NODE_BINARY);

		node->op = '^';
		node->lhs = base;
		/* Right associative, and -x binds tighter on the exponent side. */
		node->rhs = parse_unary(p);
		return node;
	}
	return base;
}

static ExprNode *
parse_unary(Parser *p)
{
	skip_space(p);
	if (*p->cursor == '-' || *p->cursor == '+') {
		char op = *p->cursor++;
		ExprNode *operand = parse_unary(p);
		ExprNode *node;

		if (op == '+')
			return operand;
		node = node_new(NODE_UNARY);
		node->op = '-';
		node->lhs = operand;
		return node;
	}
	return parse_power(p);
}

static ExprNode *
parse_term(Parser *p)
{
	ExprNode *lhs = parse_unary(p);

	for (;;) {
		int c;

		if (p->failed)
			return lhs;
		c = peek(p);
		if (c != '*' && c != '/' && c != '%')
			return lhs;
		p->cursor++;
		{
			ExprNode *node = node_new(NODE_BINARY);

			node->op = (char)c;
			node->lhs = lhs;
			node->rhs = parse_unary(p);
			lhs = node;
		}
	}
}

static ExprNode *
parse_expression(Parser *p)
{
	ExprNode *lhs = parse_term(p);

	for (;;) {
		int c;

		if (p->failed)
			return lhs;
		c = peek(p);
		if (c != '+' && c != '-')
			return lhs;
		p->cursor++;
		{
			ExprNode *node = node_new(NODE_BINARY);

			node->op = (char)c;
			node->lhs = lhs;
			node->rhs = parse_term(p);
			lhs = node;
		}
	}
}

int
expr_parse(Expr *expr, const char *text, char *err, size_t errlen)
{
	Parser p;

	memset(expr, 0, sizeof(*expr));
	p.text = text;
	p.cursor = text;
	p.expr = expr;
	p.err = err;
	p.errlen = errlen;
	p.failed = 0;

	expr->root = parse_expression(&p);
	if (!p.failed) {
		skip_space(&p);
		if (*p.cursor != '\0')
			fail(&p, "trailing characters after the expression");
	}

	if (p.failed) {
		expr_free(expr);
		return -1;
	}
	return 0;
}

void
expr_free(Expr *expr)
{
	int i;

	if (expr == NULL)
		return;
	node_free(expr->root);
	for (i = 0; i < expr->n_vars; i++)
		free(expr->var_names[i]);
	memset(expr, 0, sizeof(*expr));
}

static double
eval_node(const ExprNode *node, const double *vars)
{
	double a;
	double b;

	switch (node->kind) {
	case NODE_NUMBER:
		return node->number;
	case NODE_VARIABLE:
		return vars[node->index];
	case NODE_UNARY:
		return -eval_node(node->lhs, vars);
	case NODE_CALL:
		a = eval_node(node->lhs, vars);
		if (BUILTINS[node->index].arity == 1)
			return BUILTINS[node->index].fn1(a);
		b = eval_node(node->rhs, vars);
		return BUILTINS[node->index].fn2(a, b);
	case NODE_BINARY:
	default:
		break;
	}

	a = eval_node(node->lhs, vars);
	b = eval_node(node->rhs, vars);
	switch (node->op) {
	case '+':
		return a + b;
	case '-':
		return a - b;
	case '*':
		return a * b;
	case '/':
		return a / b;
	case '%':
		return fmod(a, b);
	case '^':
	default:
		return pow(a, b);
	}
}

double
expr_eval(const Expr *expr, const double *vars)
{
	return eval_node(expr->root, vars);
}

int
expr_var_index(const Expr *expr, const char *name)
{
	int i;

	for (i = 0; i < expr->n_vars; i++) {
		if (strcmp(expr->var_names[i], name) == 0)
			return i;
	}
	return -1;
}

typedef struct {
	char *data;
	size_t len;
	size_t cap;
} StrBuf;

static void
sb_puts(StrBuf *sb, const char *text)
{
	size_t n = strlen(text);

	if (sb->len + n + 1 > sb->cap) {
		while (sb->cap < sb->len + n + 1)
			sb->cap = sb->cap ? sb->cap * 2 : 128;
		sb->data = realloc(sb->data, sb->cap);
		if (sb->data == NULL) {
			fputs("expr: out of memory\n", stderr);
			exit(EXIT_FAILURE);
		}
	}
	memcpy(sb->data + sb->len, text, n);
	sb->len += n;
	sb->data[sb->len] = '\0';
}

static void
render(StrBuf *sb, const ExprNode *node, char *const *names)
{
	char scratch[64];

	switch (node->kind) {
	case NODE_NUMBER:
		snprintf(scratch, sizeof(scratch), "%g", node->number);
		sb_puts(sb, scratch);
		return;
	case NODE_VARIABLE:
		sb_puts(sb, names[node->index]);
		return;
	case NODE_UNARY:
		sb_puts(sb, "(-");
		render(sb, node->lhs, names);
		sb_puts(sb, ")");
		return;
	case NODE_CALL:
		sb_puts(sb, BUILTINS[node->index].name);
		sb_puts(sb, "(");
		render(sb, node->lhs, names);
		if (node->rhs != NULL) {
			sb_puts(sb, ", ");
			render(sb, node->rhs, names);
		}
		sb_puts(sb, ")");
		return;
	case NODE_BINARY:
	default:
		break;
	}

	scratch[0] = ' ';
	scratch[1] = node->op;
	scratch[2] = ' ';
	scratch[3] = '\0';
	sb_puts(sb, "(");
	render(sb, node->lhs, names);
	sb_puts(sb, scratch);
	render(sb, node->rhs, names);
	sb_puts(sb, ")");
}

char *
expr_to_string(const Expr *expr)
{
	StrBuf sb = { NULL, 0, 0 };

	sb_puts(&sb, "");
	render(&sb, expr->root, expr->var_names);
	return sb.data;
}
