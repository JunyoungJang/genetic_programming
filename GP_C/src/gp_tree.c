#include "gp_tree.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static void *
xmalloc(size_t bytes)
{
	void *p = malloc(bytes);

	if (p == NULL) {
		fputs("gp: out of memory\n", stderr);
		exit(EXIT_FAILURE);
	}
	return p;
}

static GpNode *
node_alloc(GpNodeKind kind)
{
	GpNode *node = xmalloc(sizeof(*node));

	node->kind = kind;
	node->index = 0;
	node->value = 0.0;
	node->child[0] = NULL;
	node->child[1] = NULL;
	return node;
}

GpNode *
gp_node_const(double value)
{
	GpNode *node = node_alloc(GP_NODE_CONST);

	node->value = value;
	return node;
}

GpNode *
gp_node_var(int index)
{
	GpNode *node = node_alloc(GP_NODE_VAR);

	node->index = index;
	return node;
}

GpNode *
gp_node_func(GpFunctionId id)
{
	GpNode *node = node_alloc(GP_NODE_FUNC);

	node->index = (int)id;
	return node;
}

int
gp_node_arity(const GpNode *node)
{
	const GpFunction *fn;

	if (node == NULL || node->kind != GP_NODE_FUNC)
		return 0;
	fn = gp_function((GpFunctionId)node->index);
	return fn != NULL ? fn->arity : 0;
}

int
gp_node_is_leaf(const GpNode *node)
{
	return gp_node_arity(node) == 0;
}

void
gp_tree_free(GpNode *root)
{
	int i;
	int arity;

	if (root == NULL)
		return;

	arity = gp_node_arity(root);
	for (i = 0; i < arity; i++)
		gp_tree_free(root->child[i]);
	free(root);
}

GpNode *
gp_tree_clone(const GpNode *root)
{
	GpNode *copy;
	int i;
	int arity;

	if (root == NULL)
		return NULL;

	copy = node_alloc(root->kind);
	copy->index = root->index;
	copy->value = root->value;

	arity = gp_node_arity(root);
	for (i = 0; i < arity; i++)
		copy->child[i] = gp_tree_clone(root->child[i]);
	return copy;
}

int
gp_tree_size(const GpNode *root)
{
	int total = 1;
	int i;
	int arity;

	if (root == NULL)
		return 0;

	arity = gp_node_arity(root);
	for (i = 0; i < arity; i++)
		total += gp_tree_size(root->child[i]);
	return total;
}

int
gp_tree_depth(const GpNode *root)
{
	int best = 0;
	int i;
	int arity;

	if (root == NULL)
		return 0;

	arity = gp_node_arity(root);
	for (i = 0; i < arity; i++) {
		int d = gp_tree_depth(root->child[i]) + 1;

		if (d > best)
			best = d;
	}
	return best;
}

int
gp_tree_equal(const GpNode *a, const GpNode *b)
{
	int i;
	int arity;

	if (a == NULL || b == NULL)
		return a == b;
	if (a->kind != b->kind || a->index != b->index)
		return 0;
	if (a->kind == GP_NODE_CONST && a->value != b->value)
		return 0;

	arity = gp_node_arity(a);
	for (i = 0; i < arity; i++) {
		if (!gp_tree_equal(a->child[i], b->child[i]))
			return 0;
	}
	return 1;
}

double
gp_tree_eval(const GpNode *root, const double *vars)
{
	double args[GP_MAX_ARITY];
	const GpFunction *fn;
	double result;
	int i;

	switch (root->kind) {
	case GP_NODE_CONST:
		return root->value;
	case GP_NODE_VAR:
		return vars[root->index];
	case GP_NODE_FUNC:
	default:
		break;
	}

	fn = gp_function((GpFunctionId)root->index);
	for (i = 0; i < fn->arity; i++)
		args[i] = gp_tree_eval(root->child[i], vars);

	result = fn->apply(args);

	/*
	 * Overflow can still escape an individual primitive (repeated squaring,
	 * for instance).  Collapsing it here keeps a single bad row from turning
	 * the whole fitness value into a NaN, which would silently break the
	 * comparisons used by selection.
	 */
	return isfinite(result) ? result : 0.0;
}

GpNode *
gp_tree_random_terminal(const GpTreeFactory *factory, GpRng *rng)
{
	if (factory->n_vars <= 0 || gp_rng_double(rng) < factory->const_prob) {
		double value = gp_rng_range(rng, factory->const_min, factory->const_max);

		if (factory->integer_constants)
			value = (double)(long)(value < 0.0 ? value - 0.5 : value + 0.5);
		return gp_node_const(value);
	}
	return gp_node_var((int)gp_rng_below(rng, (uint32_t)factory->n_vars));
}

static GpNode *
random_function(const GpTreeFactory *factory, GpRng *rng)
{
	const GpFunctionSet *set = factory->fset;
	uint32_t pick = gp_rng_below(rng, (uint32_t)set->count);

	return gp_node_func(set->ids[pick]);
}

GpNode *
gp_tree_grow(const GpTreeFactory *factory, GpRng *rng, int max_depth)
{
	GpNode *node;
	int i;
	int arity;

	/*
	 * At the depth limit we must stop; above it we stop half the time so
	 * that grown trees end up with irregular shapes.
	 */
	if (max_depth <= 0 || gp_rng_bool(rng))
		return gp_tree_random_terminal(factory, rng);

	node = random_function(factory, rng);
	arity = gp_node_arity(node);
	for (i = 0; i < arity; i++)
		node->child[i] = gp_tree_grow(factory, rng, max_depth - 1);
	return node;
}

GpNode *
gp_tree_full(const GpTreeFactory *factory, GpRng *rng, int depth)
{
	GpNode *node;
	int i;
	int arity;

	if (depth <= 0)
		return gp_tree_random_terminal(factory, rng);

	node = random_function(factory, rng);
	arity = gp_node_arity(node);
	for (i = 0; i < arity; i++)
		node->child[i] = gp_tree_full(factory, rng, depth - 1);
	return node;
}

GpNode *
gp_tree_ramped(const GpTreeFactory *factory, GpRng *rng, int min_depth, int max_depth)
{
	int span;
	int depth;

	if (min_depth < 1)
		min_depth = 1;
	if (max_depth < min_depth)
		max_depth = min_depth;

	span = max_depth - min_depth + 1;
	depth = min_depth + (int)gp_rng_below(rng, (uint32_t)span);

	if (gp_rng_bool(rng))
		return gp_tree_full(factory, rng, depth);
	return gp_tree_grow(factory, rng, depth);
}

static int
node_matches(const GpNode *node, GpSelectFilter filter)
{
	switch (filter) {
	case GP_SELECT_INTERNAL:
		return !gp_node_is_leaf(node);
	case GP_SELECT_LEAF:
		return gp_node_is_leaf(node);
	case GP_SELECT_ANY:
	default:
		return 1;
	}
}

int
gp_tree_count(const GpNode *root, GpSelectFilter filter)
{
	int total;
	int i;
	int arity;

	if (root == NULL)
		return 0;

	total = node_matches(root, filter) ? 1 : 0;
	arity = gp_node_arity(root);
	for (i = 0; i < arity; i++)
		total += gp_tree_count(root->child[i], filter);
	return total;
}

static GpNode **
slot_walk(GpNode **slot, GpSelectFilter filter, int *remaining)
{
	GpNode *node = *slot;
	int i;
	int arity;

	if (node == NULL)
		return NULL;

	if (node_matches(node, filter)) {
		if (*remaining == 0)
			return slot;
		(*remaining)--;
	}

	arity = gp_node_arity(node);
	for (i = 0; i < arity; i++) {
		GpNode **found = slot_walk(&node->child[i], filter, remaining);

		if (found != NULL)
			return found;
	}
	return NULL;
}

GpNode **
gp_tree_slot(GpNode **root_slot, int index, GpSelectFilter filter)
{
	int remaining = index;

	if (root_slot == NULL || *root_slot == NULL || index < 0)
		return NULL;
	return slot_walk(root_slot, filter, &remaining);
}

GpNode **
gp_tree_random_slot(GpNode **root_slot, GpRng *rng, double internal_bias)
{
	GpSelectFilter filter = GP_SELECT_ANY;
	int count;
	int pick;

	if (root_slot == NULL || *root_slot == NULL)
		return NULL;

	if (gp_rng_double(rng) < internal_bias &&
	    gp_tree_count(*root_slot, GP_SELECT_INTERNAL) > 0)
		filter = GP_SELECT_INTERNAL;

	count = gp_tree_count(*root_slot, filter);
	if (count <= 0)
		return root_slot;

	pick = (int)gp_rng_below(rng, (uint32_t)count);
	return gp_tree_slot(root_slot, pick, filter);
}

/* ------------------------------------------------------------------ */
/* Rendering                                                          */
/* ------------------------------------------------------------------ */

typedef struct {
	char *data;
	size_t len;
	size_t cap;
} StrBuf;

static void
sb_reserve(StrBuf *sb, size_t extra)
{
	size_t need = sb->len + extra + 1;

	if (need <= sb->cap)
		return;
	while (sb->cap < need)
		sb->cap = sb->cap ? sb->cap * 2 : 128;
	sb->data = realloc(sb->data, sb->cap);
	if (sb->data == NULL) {
		fputs("gp: out of memory\n", stderr);
		exit(EXIT_FAILURE);
	}
}

static void
sb_puts(StrBuf *sb, const char *text)
{
	size_t n = strlen(text);

	sb_reserve(sb, n);
	memcpy(sb->data + sb->len, text, n);
	sb->len += n;
	sb->data[sb->len] = '\0';
}

static void
render(StrBuf *sb, const GpNode *node, char *const *var_names)
{
	char scratch[64];
	const GpFunction *fn;
	int i;

	switch (node->kind) {
	case GP_NODE_CONST:
		snprintf(scratch, sizeof(scratch), "%.6g", node->value);
		sb_puts(sb, scratch);
		return;
	case GP_NODE_VAR:
		if (var_names != NULL && var_names[node->index] != NULL) {
			sb_puts(sb, var_names[node->index]);
		} else {
			snprintf(scratch, sizeof(scratch), "x%d", node->index);
			sb_puts(sb, scratch);
		}
		return;
	case GP_NODE_FUNC:
	default:
		break;
	}

	fn = gp_function((GpFunctionId)node->index);
	if (fn->arity == 2 && fn->symbol != NULL) {
		sb_puts(sb, "(");
		render(sb, node->child[0], var_names);
		sb_puts(sb, " ");
		sb_puts(sb, fn->symbol);
		sb_puts(sb, " ");
		render(sb, node->child[1], var_names);
		sb_puts(sb, ")");
		return;
	}

	sb_puts(sb, fn->name);
	sb_puts(sb, "(");
	for (i = 0; i < fn->arity; i++) {
		if (i > 0)
			sb_puts(sb, ", ");
		render(sb, node->child[i], var_names);
	}
	sb_puts(sb, ")");
}

char *
gp_tree_to_string(const GpNode *root, char *const *var_names)
{
	StrBuf sb = { NULL, 0, 0 };

	sb_reserve(&sb, 0);
	sb.data[0] = '\0';
	if (root != NULL)
		render(&sb, root, var_names);
	return sb.data;
}

void
gp_tree_print(FILE *out, const GpNode *root, char *const *var_names)
{
	char *text = gp_tree_to_string(root, var_names);

	fputs(text, out);
	free(text);
}
