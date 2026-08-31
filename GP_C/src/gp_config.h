/*
 * Run configuration and command line parsing.
 *
 * Every knob that used to be a #define in gp.c is now a runtime option, so
 * sweeping parameters no longer means recompiling.
 */
#ifndef GP_CONFIG_H
#define GP_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "gp_function.h"

typedef enum {
	GP_METRIC_MAE = 0, /* mean absolute error */
	GP_METRIC_MSE,     /* mean squared error */
	GP_METRIC_RMSE     /* root mean squared error */
} GpMetric;

typedef struct {
	const char *dataset_path;

	int pop_size;
	int generations;
	int runs;
	int tournament_size;
	int elitism;

	int max_depth;      /* hard ceiling enforced after every operator */
	int init_min_depth;
	int init_max_depth;

	double crossover_rate;
	double subtree_mutation_rate;
	double point_mutation_rate;
	double const_mutation_rate;
	/* Whatever probability is left over becomes plain reproduction. */

	double const_mutation_sigma;
	/*
	 * When positive, the constant perturbation step becomes
	 * const_temperature * best_error instead of const_mutation_sigma, so
	 * numeric tuning anneals as the run converges.
	 */
	double const_temperature;
	double internal_bias; /* chance of aiming crossover at an internal node */

	double const_min;
	double const_max;
	double const_prob;
	int integer_constants;

	GpMetric metric;
	double target_error;
	double parsimony;   /* fitness penalty per node */
	int linear_scaling; /* fit y ~ a + b*program before scoring */

	int stagnation_limit;      /* generations without progress before a restart */
	double restart_fraction;   /* share of the population replaced on restart */

	double train_fraction;

	uint64_t seed;
	int seed_is_random;

	int report_every;
	int quiet;
	int show_history;

	GpFunctionSet fset;
} GpConfig;

void gp_config_defaults(GpConfig *cfg);

/*
 * Returns 0 on success, 1 when help was printed and the caller should exit
 * successfully, and -1 on a bad argument (message written to `err`).
 */
int gp_config_parse(GpConfig *cfg, int argc, char **argv, char *err, size_t errlen);

int gp_config_validate(const GpConfig *cfg, char *err, size_t errlen);

void gp_config_usage(const char *program);

const char *gp_metric_name(GpMetric metric);

#endif /* GP_CONFIG_H */
