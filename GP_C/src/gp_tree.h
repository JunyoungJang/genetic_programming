/*
 * Program trees: the individuals of the genetic programming population.
 *
 * A node is either a constant, a reference to an input variable, or an
 * application of a primitive from the function set.  Depth is measured so
 * that a bare terminal has depth 0, matching the convention used by the
 * original implementation.
 */
#ifndef GP_TREE_H
#define GP_TREE_H

#include <stdio.h>

#include "gp_function.h"
#include "gp_rng.h"

typedef enum {
	GP_NODE_CONST = 0,
	GP_NODE_VAR,
	GP_NODE_FUNC
} GpNodeKind;

typedef struct GpNode {
	GpNodeKind kind;
	int index;    /* variable index, or GpFunctionId for GP_NODE_FUNC */
	double value; /* payload for GP_NODE_CONST */
	struct GpNode *child[GP_MAX_ARITY];
} GpNode;

/* Everything a random tree generator needs to know about the problem. */
typedef struct {
	const GpFunctionSet *fset;
	int n_vars;
	double const_min;
	double const_max;
	double const_prob;    /* chance that a terminal is a constant */
	int integer_constants;
} GpTreeFactory;

GpNode *gp_node_const(double value);
GpNode *gp_node_var(int index);
GpNode *gp_node_func(GpFunctionId id);

int gp_node_arity(const GpNode *node);
int gp_node_is_leaf(const GpNode *node);

void gp_tree_free(GpNode *root);
GpNode *gp_tree_clone(const GpNode *root);

int gp_tree_size(const GpNode *root);
int gp_tree_depth(const GpNode *root);
int gp_tree_equal(const GpNode *a, const GpNode *b);

/* Evaluates the tree for one row of input; always returns a finite double. */
double gp_tree_eval(const GpNode *root, const double *vars);

GpNode *gp_tree_random_terminal(const GpTreeFactory *factory, GpRng *rng);

/* Koza's "grow": branches may stop early, giving irregular shapes. */
GpNode *gp_tree_grow(const GpTreeFactory *factory, GpRng *rng, int max_depth);

/* Koza's "full": every branch runs to exactly `depth`. */
GpNode *gp_tree_full(const GpTreeFactory *factory, GpRng *rng, int depth);

/* Ramped half-and-half: a random depth in range, half grown and half full. */
GpNode *gp_tree_ramped(const GpTreeFactory *factory, GpRng *rng,
                       int min_depth, int max_depth);

typedef enum {
	GP_SELECT_ANY = 0,
	GP_SELECT_INTERNAL,
	GP_SELECT_LEAF
} GpSelectFilter;

int gp_tree_count(const GpNode *root, GpSelectFilter filter);

/*
 * Returns the slot (the parent's child pointer, or `root_slot` itself) that
 * holds the `index`-th matching node in preorder, so callers can splice a
 * subtree in without special-casing the root.  NULL if out of range.
 */
GpNode **gp_tree_slot(GpNode **root_slot, int index, GpSelectFilter filter);

/*
 * Picks a slot uniformly at random.  With probability `internal_bias` the
 * choice is restricted to internal nodes, which keeps crossover from almost
 * always swapping single leaves (Koza's 90/10 rule).
 */
GpNode **gp_tree_random_slot(GpNode **root_slot, GpRng *rng, double internal_bias);

void gp_tree_print(FILE *out, const GpNode *root, char *const *var_names);

/* Caller owns the returned buffer. */
char *gp_tree_to_string(const GpNode *root, char *const *var_names);

#endif /* GP_TREE_H */
