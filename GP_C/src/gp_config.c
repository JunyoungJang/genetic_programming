#include "gp_config.h"

#include "gp_rng.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void
gp_config_defaults(GpConfig *cfg)
{
	memset(cfg, 0, sizeof(*cfg));

	cfg->dataset_path = NULL;
	cfg->pop_size = 1000;
	cfg->generations = 200;
	cfg->runs = 1;
	cfg->tournament_size = 7;
	cfg->elitism = 2;

	cfg->max_depth = 8;
	cfg->init_min_depth = 2;
	cfg->init_max_depth = 6;

	cfg->crossover_rate = 0.70;
	cfg->subtree_mutation_rate = 0.15;
	cfg->point_mutation_rate = 0.05;
	cfg->const_mutation_rate = 0.05;

	cfg->const_mutation_sigma = 0.5;
	cfg->const_temperature = 1.0;
	cfg->internal_bias = 0.9;

	cfg->const_min = -5.0;
	cfg->const_max = 5.0;
	cfg->const_prob = 0.4;
	cfg->integer_constants = 0;

	cfg->metric = GP_METRIC_RMSE;
	cfg->target_error = 1e-4;
	cfg->parsimony = 0.0;
	cfg->linear_scaling = 0;

	cfg->stagnation_limit = 30;
	cfg->restart_fraction = 0.5;

	cfg->train_fraction = 1.0;

	cfg->seed = 20130101u;
	cfg->seed_is_random = 0;

	cfg->report_every = 10;
	cfg->quiet = 0;
	cfg->show_history = 0;

	gp_function_set_default(&cfg->fset);
}

const char *
gp_metric_name(GpMetric metric)
{
	switch (metric) {
	case GP_METRIC_MAE:
		return "mae";
	case GP_METRIC_MSE:
		return "mse";
	case GP_METRIC_RMSE:
	default:
		return "rmse";
	}
}

void
gp_config_usage(const char *program)
{
	printf(
"Genetic programming for symbolic regression.\n"
"\n"
"Usage: %s [options] <dataset>\n"
"\n"
"The dataset is a text file of whitespace- or comma-separated rows where the\n"
"last column is the target and the preceding columns are input variables.\n"
"\n"
"Population and search\n"
"  --pop-size N            individuals per generation (default 1000)\n"
"  --generations N         maximum generations per run (default 200)\n"
"  --runs N                independent runs; reports a success rate (default 1)\n"
"  --tournament N          tournament size for selection (default 7)\n"
"  --elitism N             best individuals copied verbatim (default 2)\n"
"  --seed N|random         RNG seed; results are reproducible (default 20130101)\n"
"\n"
"Program shape\n"
"  --max-depth N           hard depth ceiling for any individual (default 8)\n"
"  --init-min-depth N      ramped half-and-half lower bound (default 2)\n"
"  --init-max-depth N      ramped half-and-half upper bound (default 6)\n"
"  --functions LIST        comma-separated primitives (default add,sub,mul,div)\n"
"                          available: add sub mul div min max neg abs sqrt\n"
"                                     square exp log sin cos tanh\n"
"\n"
"Genetic operators (remaining probability becomes reproduction)\n"
"  --crossover P           subtree crossover rate (default 0.70)\n"
"  --subtree-mutation P    subtree mutation rate (default 0.15)\n"
"  --point-mutation P      point mutation rate (default 0.05)\n"
"  --const-mutation P      constant perturbation rate (default 0.05)\n"
"  --const-sigma X         stddev of the constant perturbation, used only when\n"
"                          --const-temperature is 0 (default 0.5)\n"
"  --const-temperature X   anneal that stddev to X * current best error, so\n"
"                          tuning gets finer as the run converges; 0 uses the\n"
"                          fixed --const-sigma instead (default 1)\n"
"  --internal-bias P       chance of cutting at an internal node (default 0.9)\n"
"\n"
"Constants\n"
"  --const-min X           lower bound for random constants (default -5)\n"
"  --const-max X           upper bound for random constants (default 5)\n"
"  --const-prob P          chance a terminal is a constant (default 0.4)\n"
"  --integer-constants     restrict random constants to integers\n"
"\n"
"Fitness\n"
"  --metric mae|mse|rmse   error measure (default rmse)\n"
"  --target X              stop once the error reaches X (default 1e-4)\n"
"  --parsimony X           penalty added per tree node (default 0)\n"
"  --linear-scaling        fit y ~ a + b*program before scoring\n"
"  --train-fraction P      hold out the rest of the rows for testing (default 1)\n"
"\n"
"Restarts and reporting\n"
"  --stagnation N          generations without progress before a partial\n"
"                          restart; 0 disables (default 30)\n"
"  --restart-fraction P    share of the population replaced (default 0.5)\n"
"  --report-every N        print progress every N generations; 0 for silent\n"
"  --history               print the best-of-generation error series as CSV\n"
"  --quiet                 only print the final result\n"
"  -h, --help              show this message\n"
"\n"
"Exit status\n"
"  0  at least one run reached the target error\n"
"  1  the run could not start (bad options, unreadable dataset)\n"
"  2  the search finished without reaching the target error\n",
	program);
}

static int
parse_int(const char *text, int *out)
{
	char *end = NULL;
	long value = strtol(text, &end, 10);

	if (end == text || *end != '\0')
		return 0;
	*out = (int)value;
	return 1;
}

static int
parse_double_opt(const char *text, double *out)
{
	char *end = NULL;
	double value = strtod(text, &end);

	if (end == text || *end != '\0')
		return 0;
	*out = value;
	return 1;
}

#define NEED_VALUE(name)                                                  \
	do {                                                              \
		if (i + 1 >= argc) {                                      \
			snprintf(err, errlen, "%s requires a value", name); \
			return -1;                                        \
		}                                                         \
		value = argv[++i];                                        \
	} while (0)

#define WANT_INT(field, name)                                             \
	do {                                                              \
		NEED_VALUE(name);                                         \
		if (!parse_int(value, &cfg->field)) {                     \
			snprintf(err, errlen, "%s expects an integer, got '%s'", \
			         name, value);                            \
			return -1;                                        \
		}                                                         \
	} while (0)

#define WANT_DOUBLE(field, name)                                          \
	do {                                                              \
		NEED_VALUE(name);                                         \
		if (!parse_double_opt(value, &cfg->field)) {              \
			snprintf(err, errlen, "%s expects a number, got '%s'", \
			         name, value);                            \
			return -1;                                        \
		}                                                         \
	} while (0)

int
gp_config_parse(GpConfig *cfg, int argc, char **argv, char *err, size_t errlen)
{
	int i;

	gp_config_defaults(cfg);

	for (i = 1; i < argc; i++) {
		const char *arg = argv[i];
		const char *value;

		if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
			gp_config_usage(argv[0]);
			return 1;
		} else if (strcmp(arg, "--pop-size") == 0) {
			WANT_INT(pop_size, "--pop-size");
		} else if (strcmp(arg, "--generations") == 0) {
			WANT_INT(generations, "--generations");
		} else if (strcmp(arg, "--runs") == 0) {
			WANT_INT(runs, "--runs");
		} else if (strcmp(arg, "--tournament") == 0) {
			WANT_INT(tournament_size, "--tournament");
		} else if (strcmp(arg, "--elitism") == 0) {
			WANT_INT(elitism, "--elitism");
		} else if (strcmp(arg, "--max-depth") == 0) {
			WANT_INT(max_depth, "--max-depth");
		} else if (strcmp(arg, "--init-min-depth") == 0) {
			WANT_INT(init_min_depth, "--init-min-depth");
		} else if (strcmp(arg, "--init-max-depth") == 0) {
			WANT_INT(init_max_depth, "--init-max-depth");
		} else if (strcmp(arg, "--stagnation") == 0) {
			WANT_INT(stagnation_limit, "--stagnation");
		} else if (strcmp(arg, "--report-every") == 0) {
			WANT_INT(report_every, "--report-every");
		} else if (strcmp(arg, "--crossover") == 0) {
			WANT_DOUBLE(crossover_rate, "--crossover");
		} else if (strcmp(arg, "--subtree-mutation") == 0) {
			WANT_DOUBLE(subtree_mutation_rate, "--subtree-mutation");
		} else if (strcmp(arg, "--point-mutation") == 0) {
			WANT_DOUBLE(point_mutation_rate, "--point-mutation");
		} else if (strcmp(arg, "--const-mutation") == 0) {
			WANT_DOUBLE(const_mutation_rate, "--const-mutation");
		} else if (strcmp(arg, "--const-sigma") == 0) {
			WANT_DOUBLE(const_mutation_sigma, "--const-sigma");
		} else if (strcmp(arg, "--const-temperature") == 0) {
			WANT_DOUBLE(const_temperature, "--const-temperature");
		} else if (strcmp(arg, "--internal-bias") == 0) {
			WANT_DOUBLE(internal_bias, "--internal-bias");
		} else if (strcmp(arg, "--const-min") == 0) {
			WANT_DOUBLE(const_min, "--const-min");
		} else if (strcmp(arg, "--const-max") == 0) {
			WANT_DOUBLE(const_max, "--const-max");
		} else if (strcmp(arg, "--const-prob") == 0) {
			WANT_DOUBLE(const_prob, "--const-prob");
		} else if (strcmp(arg, "--target") == 0) {
			WANT_DOUBLE(target_error, "--target");
		} else if (strcmp(arg, "--parsimony") == 0) {
			WANT_DOUBLE(parsimony, "--parsimony");
		} else if (strcmp(arg, "--restart-fraction") == 0) {
			WANT_DOUBLE(restart_fraction, "--restart-fraction");
		} else if (strcmp(arg, "--train-fraction") == 0) {
			WANT_DOUBLE(train_fraction, "--train-fraction");
		} else if (strcmp(arg, "--integer-constants") == 0) {
			cfg->integer_constants = 1;
		} else if (strcmp(arg, "--linear-scaling") == 0) {
			cfg->linear_scaling = 1;
		} else if (strcmp(arg, "--history") == 0) {
			cfg->show_history = 1;
		} else if (strcmp(arg, "--quiet") == 0) {
			cfg->quiet = 1;
		} else if (strcmp(arg, "--metric") == 0) {
			NEED_VALUE("--metric");
			if (strcmp(value, "mae") == 0) {
				cfg->metric = GP_METRIC_MAE;
			} else if (strcmp(value, "mse") == 0) {
				cfg->metric = GP_METRIC_MSE;
			} else if (strcmp(value, "rmse") == 0) {
				cfg->metric = GP_METRIC_RMSE;
			} else {
				snprintf(err, errlen,
				         "--metric expects mae, mse or rmse, got '%s'", value);
				return -1;
			}
		} else if (strcmp(arg, "--functions") == 0) {
			NEED_VALUE("--functions");
			if (gp_function_set_parse(&cfg->fset, value, err, errlen) != 0)
				return -1;
		} else if (strcmp(arg, "--seed") == 0) {
			NEED_VALUE("--seed");
			if (strcmp(value, "random") == 0) {
				cfg->seed_is_random = 1;
				cfg->seed = gp_rng_entropy();
			} else {
				char *end = NULL;
				unsigned long long parsed = strtoull(value, &end, 10);

				if (end == value || *end != '\0') {
					snprintf(err, errlen,
					         "--seed expects an integer or 'random', got '%s'",
					         value);
					return -1;
				}
				cfg->seed = (uint64_t)parsed;
			}
		} else if (arg[0] == '-' && arg[1] != '\0') {
			snprintf(err, errlen, "unknown option '%s' (try --help)", arg);
			return -1;
		} else {
			if (cfg->dataset_path != NULL) {
				snprintf(err, errlen,
				         "more than one dataset given ('%s' and '%s')",
				         cfg->dataset_path, arg);
				return -1;
			}
			cfg->dataset_path = arg;
		}
	}

	return 0;
}

#undef NEED_VALUE
#undef WANT_INT
#undef WANT_DOUBLE

static int
check_probability(double value, const char *name, char *err, size_t errlen)
{
	if (value < 0.0 || value > 1.0) {
		snprintf(err, errlen, "%s must be between 0 and 1", name);
		return -1;
	}
	return 0;
}

int
gp_config_validate(const GpConfig *cfg, char *err, size_t errlen)
{
	double operator_total;

	if (cfg->dataset_path == NULL) {
		snprintf(err, errlen, "no dataset given (try --help)");
		return -1;
	}
	if (cfg->pop_size < 2) {
		snprintf(err, errlen, "--pop-size must be at least 2");
		return -1;
	}
	if (cfg->generations < 1) {
		snprintf(err, errlen, "--generations must be at least 1");
		return -1;
	}
	if (cfg->runs < 1) {
		snprintf(err, errlen, "--runs must be at least 1");
		return -1;
	}
	if (cfg->tournament_size < 1 || cfg->tournament_size > cfg->pop_size) {
		snprintf(err, errlen, "--tournament must be between 1 and the population size");
		return -1;
	}
	if (cfg->elitism < 0 || cfg->elitism >= cfg->pop_size) {
		snprintf(err, errlen, "--elitism must be between 0 and pop-size - 1");
		return -1;
	}
	if (cfg->max_depth < 1) {
		snprintf(err, errlen, "--max-depth must be at least 1");
		return -1;
	}
	if (cfg->init_min_depth < 1 || cfg->init_max_depth < cfg->init_min_depth) {
		snprintf(err, errlen, "--init-min-depth must be >= 1 and <= --init-max-depth");
		return -1;
	}
	if (cfg->init_max_depth > cfg->max_depth) {
		snprintf(err, errlen, "--init-max-depth cannot exceed --max-depth");
		return -1;
	}
	if (cfg->const_min > cfg->const_max) {
		snprintf(err, errlen, "--const-min cannot exceed --const-max");
		return -1;
	}
	if (cfg->target_error < 0.0) {
		snprintf(err, errlen, "--target cannot be negative");
		return -1;
	}
	if (cfg->parsimony < 0.0) {
		snprintf(err, errlen, "--parsimony cannot be negative");
		return -1;
	}
	if (cfg->const_mutation_sigma < 0.0 || cfg->const_temperature < 0.0) {
		snprintf(err, errlen, "--const-sigma and --const-temperature cannot be negative");
		return -1;
	}
	if (cfg->train_fraction <= 0.0 || cfg->train_fraction > 1.0) {
		snprintf(err, errlen, "--train-fraction must be in (0, 1]");
		return -1;
	}

	if (check_probability(cfg->crossover_rate, "--crossover", err, errlen) != 0 ||
	    check_probability(cfg->subtree_mutation_rate, "--subtree-mutation", err, errlen) != 0 ||
	    check_probability(cfg->point_mutation_rate, "--point-mutation", err, errlen) != 0 ||
	    check_probability(cfg->const_mutation_rate, "--const-mutation", err, errlen) != 0 ||
	    check_probability(cfg->internal_bias, "--internal-bias", err, errlen) != 0 ||
	    check_probability(cfg->const_prob, "--const-prob", err, errlen) != 0 ||
	    check_probability(cfg->restart_fraction, "--restart-fraction", err, errlen) != 0)
		return -1;

	operator_total = cfg->crossover_rate + cfg->subtree_mutation_rate +
	                 cfg->point_mutation_rate + cfg->const_mutation_rate;
	if (operator_total > 1.0 + 1e-9) {
		snprintf(err, errlen,
		         "operator rates sum to %.3f; they must total at most 1",
		         operator_total);
		return -1;
	}

	return 0;
}
