/*
 * Training data loading.
 *
 * Accepts whitespace- or comma-separated numeric rows where the last column
 * is the target value and every preceding column is an input variable.  The
 * number of variables and the number of rows are both inferred from the
 * file, so multi-variable problems need no recompilation.
 *
 *   # optional comment
 *   x0, x1, y      <- optional header, used for pretty printing
 *   -1  2   3
 *    0  1   1
 */
#ifndef GP_DATASET_H
#define GP_DATASET_H

#include <stddef.h>

#include "gp_rng.h"

typedef struct {
	int n_rows;
	int n_vars;
	double *x; /* row-major, n_rows * n_vars */
	double *y; /* n_rows */
	char **var_names;
	char *target_name;
} GpDataset;

void gp_dataset_init(GpDataset *ds);

int gp_dataset_load(GpDataset *ds, const char *path, char *err, size_t errlen);

void gp_dataset_free(GpDataset *ds);

const double *gp_dataset_row(const GpDataset *ds, int row);

/*
 * Randomly partitions `src` into a training and a held-out test set.  A
 * `train_frac` of 1.0 (or a dataset too small to split) puts every row in
 * `train` and leaves `test` empty.  Both outputs own their memory.
 */
int gp_dataset_split(const GpDataset *src, double train_frac, GpRng *rng,
                     GpDataset *train, GpDataset *test);

#endif /* GP_DATASET_H */
