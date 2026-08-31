#include "gp_simplify.h"

#include <math.h>
#include <stdlib.h>

static int
is_const(const GpNode *node, double value)
{
	return node->kind == GP_NODE_CONST && node->value == value;
}

static GpNode *
take_child(GpNode *parent, int which)
{
	GpNode *child = parent->child[which];

	parent->child[which] = NULL;
	gp_tree_free(parent);
	return child;
}

static GpNode *
replace_with_const(GpNode *node, double value)
{
	gp_tree_free(node);
	return gp_node_const(value);
}

static int
all_children_const(const GpNode *node, int arity)
{
	int i;

	for (i = 0; i < arity; i++) {
		if (node->child[i]->kind != GP_NODE_CONST)
			return 0;
	}
	return 1;
}

GpNode *
gp_simplify(GpNode *root)
{
	int arity;
	int i;
	GpFunctionId id;

	if (root == NULL)
		return NULL;

	arity = gp_node_arity(root);
	if (arity == 0)
		return root;

	for (i = 0; i < arity; i++)
		root->child[i] = gp_simplify(root->child[i]);

	if (all_children_const(root, arity)) {
		double folded = gp_tree_eval(root, NULL);

		if (isfinite(folded))
			return replace_with_const(root, folded);
	}

	id = (GpFunctionId)root->index;
	switch (id) {
	case GP_FN_ADD:
		if (is_const(root->child[1], 0.0))
			return take_child(root, 0);
		if (is_const(root->child[0], 0.0))
			return take_child(root, 1);
		break;
	case GP_FN_SUB:
		if (is_const(root->child[1], 0.0))
			return take_child(root, 0);
		if (gp_tree_equal(root->child[0], root->child[1]))
			return replace_with_const(root, 0.0);
		break;
	case GP_FN_MUL:
		if (is_const(root->child[1], 1.0))
			return take_child(root, 0);
		if (is_const(root->child[0], 1.0))
			return take_child(root, 1);
		if (is_const(root->child[0], 0.0) || is_const(root->child[1], 0.0))
			return replace_with_const(root, 0.0);
		break;
	case GP_FN_DIV:
		if (is_const(root->child[1], 1.0))
			return take_child(root, 0);
		/*
		 * x / x is 1 for every x: the ordinary case divides equal
		 * non-zero values, and the protected case also yields 1.
		 */
		if (gp_tree_equal(root->child[0], root->child[1]))
			return replace_with_const(root, 1.0);
		/*
		 * A divisor inside the protected guard band always yields 1,
		 * whatever the numerator evaluates to.
		 */
		if (root->child[1]->kind == GP_NODE_CONST &&
		    fabs(root->child[1]->value) < 1e-9)
			return replace_with_const(root, 1.0);
		break;
	case GP_FN_MIN:
	case GP_FN_MAX:
		if (gp_tree_equal(root->child[0], root->child[1]))
			return take_child(root, 0);
		break;
	case GP_FN_NEG:
		if (root->child[0]->kind == GP_NODE_FUNC &&
		    root->child[0]->index == GP_FN_NEG) {
			GpNode *inner = take_child(root, 0);

			return take_child(inner, 0);
		}
		break;
	case GP_FN_ABS:
	case GP_FN_SQUARE:
		if (root->child[0]->kind == GP_NODE_FUNC &&
		    root->child[0]->index == GP_FN_NEG) {
			/* |-u| == |u| and (-u)^2 == u^2. */
			GpNode *inner = root->child[0];

			root->child[0] = take_child(inner, 0);
		}
		if (id == GP_FN_ABS && root->child[0]->kind == GP_NODE_FUNC &&
		    root->child[0]->index == GP_FN_ABS)
			return take_child(root, 0);
		break;
	default:
		break;
	}

	return root;
}
