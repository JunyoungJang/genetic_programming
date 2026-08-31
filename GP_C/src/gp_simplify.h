/*
 * Algebraic tidy-up of an evolved program.
 *
 * Evolved trees are full of dead weight such as `(x * 1) + 0`.  Simplifying
 * makes the reported solution readable without changing what it computes:
 * every rewrite here is exact under the protected primitive semantics.
 * The search itself is left untouched, so the reported result is only a
 * cleaner rendering of the individual that was actually evaluated.
 */
#ifndef GP_SIMPLIFY_H
#define GP_SIMPLIFY_H

#include "gp_tree.h"

/* Consumes `root` and returns the simplified tree. */
GpNode *gp_simplify(GpNode *root);

#endif /* GP_SIMPLIFY_H */
