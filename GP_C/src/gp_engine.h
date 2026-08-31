/*
 * The evolutionary loop.
 *
 * One call to gp_run() performs a single independent run: initialise a
 * population, then repeatedly evaluate, select and breed until the target
 * error is reached or the generation budget runs out.
 */
#ifndef GP_ENGINE_H
#define GP_ENGINE_H

#include <stdio.h>

#include "gp_config.h"
#include "gp_dataset.h"
#include "gp_tree.h"

typedef struct {
	GpNode *root;
	double raw_error;  /* metric on the training rows */
	double fitness;    /* raw_error plus the parsimony penalty */
	double scale_a;    /* linear scaling intercept (0 when disabled) */
	double scale_b;    /* linear scaling slope (1 when disabled) */
	int size;
	int depth;
	int evaluated;
} GpIndividual;

typedef struct {
	int solved;
	int generations_used;
	int restarts;

	GpNode *best;      /* owned by the result */
	double scale_a;
	double scale_b;
	double train_error;
	double test_error; /* NaN when no test rows were held out */
	int size;
	int depth;

	double *history;   /* best training error per generation */
	int history_len;
} GpRunResult;

void gp_run_result_init(GpRunResult *result);
void gp_run_result_free(GpRunResult *result);

/*
 * Runs the search. `test` may be NULL or empty. Progress is written to
 * `log` (may be NULL). Returns 0 on success, -1 on allocation failure.
 */
int gp_run(const GpConfig *cfg, const GpDataset *train, const GpDataset *test,
           uint64_t seed, GpRunResult *result, FILE *log);

/*
 * Error of `root` on `data` under `cfg`'s metric, applying the given linear
 * scaling. Exposed so callers can score a finished program on held-out rows.
 */
double gp_evaluate_error(const GpNode *root, const GpDataset *data,
                         GpMetric metric, double scale_a, double scale_b);

#endif /* GP_ENGINE_H */
