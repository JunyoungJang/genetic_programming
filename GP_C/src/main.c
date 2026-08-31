/*
 * Command line front end for the genetic programming system.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_config.h"
#include "gp_dataset.h"
#include "gp_engine.h"
#include "gp_simplify.h"

#define GP_ERRBUF 256

static void
print_header(const GpConfig *cfg, const GpDataset *train, const GpDataset *test)
{
	char functions[256];

	gp_function_set_describe(&cfg->fset, functions, sizeof(functions));

	printf("dataset    : %s (%d row%s, %d variable%s)\n",
	       cfg->dataset_path,
	       train->n_rows + test->n_rows,
	       (train->n_rows + test->n_rows) == 1 ? "" : "s",
	       train->n_vars, train->n_vars == 1 ? "" : "s");
	if (test->n_rows > 0)
		printf("split      : %d training / %d held out\n", train->n_rows, test->n_rows);
	printf("primitives : %s\n", functions);
	printf("fitness    : %s, target %g%s%s\n",
	       gp_metric_name(cfg->metric), cfg->target_error,
	       cfg->linear_scaling ? ", linear scaling" : "",
	       cfg->parsimony > 0.0 ? ", parsimony pressure" : "");
	printf("population : %d individuals, %d generations, tournament %d, elitism %d\n",
	       cfg->pop_size, cfg->generations, cfg->tournament_size, cfg->elitism);
	printf("depth      : init %d-%d, ceiling %d\n",
	       cfg->init_min_depth, cfg->init_max_depth, cfg->max_depth);
	printf("seed       : %llu%s\n",
	       (unsigned long long)cfg->seed, cfg->seed_is_random ? " (random)" : "");
	printf("\n");
}

static void
print_solution(const GpConfig *cfg, const GpDataset *train, const GpRunResult *result)
{
	GpNode *pretty = gp_simplify(gp_tree_clone(result->best));
	char *text = gp_tree_to_string(pretty, train->var_names);
	int i;

	printf("  %s(", train->target_name != NULL ? train->target_name : "y");
	for (i = 0; i < train->n_vars; i++)
		printf("%s%s", i == 0 ? "" : ", ", train->var_names[i]);
	printf(") = ");

	if (cfg->linear_scaling && (result->scale_a != 0.0 || result->scale_b != 1.0))
		printf("%.6g + %.6g * (%s)\n", result->scale_a, result->scale_b, text);
	else
		printf("%s\n", text);

	printf("  train %s %.6g", gp_metric_name(cfg->metric), result->train_error);
	if (!isnan(result->test_error))
		printf("   test %s %.6g", gp_metric_name(cfg->metric), result->test_error);
	printf("   size %d   depth %d", result->size, result->depth);
	if (gp_tree_size(pretty) < result->size)
		printf("   (%d nodes once simplified)", gp_tree_size(pretty));
	printf("\n");

	free(text);
	gp_tree_free(pretty);
}

static int
compare_doubles(const void *lhs, const void *rhs)
{
	double a = *(const double *)lhs;
	double b = *(const double *)rhs;

	if (a < b)
		return -1;
	return a > b ? 1 : 0;
}

static double
median(double *values, int n)
{
	if (n == 0)
		return NAN;
	qsort(values, (size_t)n, sizeof(*values), compare_doubles);
	if (n % 2 == 1)
		return values[n / 2];
	return 0.5 * (values[n / 2 - 1] + values[n / 2]);
}

int
main(int argc, char **argv)
{
	GpConfig cfg;
	GpDataset full;
	GpDataset train;
	GpDataset test;
	GpRng split_rng;
	char err[GP_ERRBUF];
	double *errors;
	double *gens;
	double best_overall = INFINITY;
	int solved_count = 0;
	int status;
	int run;

	status = gp_config_parse(&cfg, argc, argv, err, sizeof(err));
	if (status == 1)
		return EXIT_SUCCESS;
	if (status != 0) {
		fprintf(stderr, "gp: %s\n", err);
		return EXIT_FAILURE;
	}
	if (gp_config_validate(&cfg, err, sizeof(err)) != 0) {
		fprintf(stderr, "gp: %s\n", err);
		return EXIT_FAILURE;
	}

	if (gp_dataset_load(&full, cfg.dataset_path, err, sizeof(err)) != 0) {
		fprintf(stderr, "gp: %s\n", err);
		return EXIT_FAILURE;
	}

	gp_rng_seed(&split_rng, cfg.seed ^ 0x5bf03635ULL);
	if (gp_dataset_split(&full, cfg.train_fraction, &split_rng, &train, &test) != 0) {
		fprintf(stderr, "gp: out of memory while splitting the dataset\n");
		gp_dataset_free(&full);
		return EXIT_FAILURE;
	}

	errors = calloc((size_t)cfg.runs, sizeof(*errors));
	gens = calloc((size_t)cfg.runs, sizeof(*gens));
	if (errors == NULL || gens == NULL) {
		fprintf(stderr, "gp: out of memory\n");
		return EXIT_FAILURE;
	}

	if (!cfg.quiet)
		print_header(&cfg, &train, &test);

	for (run = 0; run < cfg.runs; run++) {
		GpRunResult result;
		FILE *log = cfg.quiet ? NULL : stdout;

		if (!cfg.quiet && cfg.runs > 1)
			printf("run %d/%d (seed %llu)\n", run + 1, cfg.runs,
			       (unsigned long long)(cfg.seed + (uint64_t)run));

		if (gp_run(&cfg, &train, &test, cfg.seed + (uint64_t)run, &result, log) != 0) {
			fprintf(stderr, "gp: run %d failed to allocate memory\n", run + 1);
			gp_run_result_free(&result);
			break;
		}

		errors[run] = result.train_error;
		gens[run] = result.generations_used;
		if (result.solved)
			solved_count++;
		if (result.train_error < best_overall)
			best_overall = result.train_error;

		if (!cfg.quiet) {
			printf("  %s after %d generation%s (%d restart%s)\n",
			       result.solved ? "solved" : "stopped",
			       result.generations_used,
			       result.generations_used == 1 ? "" : "s",
			       result.restarts, result.restarts == 1 ? "" : "s");
		}

		print_solution(&cfg, &train, &result);

		if (cfg.show_history) {
			int g;

			printf("  history: generation,best_%s\n", gp_metric_name(cfg.metric));
			for (g = 0; g < result.history_len; g++)
				printf("  %d,%.10g\n", g, result.history[g]);
		}

		if (!cfg.quiet)
			printf("\n");

		gp_run_result_free(&result);
	}

	if (cfg.runs > 1) {
		printf("summary: solved %d/%d runs, best %s %.6g, median generations %g\n",
		       solved_count, cfg.runs, gp_metric_name(cfg.metric), best_overall,
		       median(gens, cfg.runs));
	}

	free(errors);
	free(gens);
	gp_dataset_free(&train);
	gp_dataset_free(&test);
	gp_dataset_free(&full);

	/*
	 * Exit 0 when at least one run reached the target and 2 when none did,
	 * leaving 1 to mean "the program could not run at all".
	 */
	return solved_count > 0 ? EXIT_SUCCESS : 2;
}
