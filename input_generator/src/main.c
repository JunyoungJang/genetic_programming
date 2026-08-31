/*
 * gpgen - build training datasets for the genetic programming solver.
 *
 * Give it a formula and it samples that formula over a grid (or at random
 * points), optionally adding noise, and writes rows in the format the
 * solver reads:  x0 x1 ... y
 */
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "expr.h"

#define MAX_VARS EXPR_MAX_VARS
#define MAX_ROWS 5000000L

typedef struct {
	uint64_t state;
} Rng;

static void
rng_seed(Rng *rng, uint64_t seed)
{
	rng->state = seed ? seed : 0x9e3779b97f4a7c15ULL;
}

static uint64_t
rng_next(Rng *rng)
{
	uint64_t x = rng->state;

	x ^= x << 13;
	x ^= x >> 7;
	x ^= x << 17;
	rng->state = x;
	return x;
}

static double
rng_double(Rng *rng)
{
	return (double)(rng_next(rng) >> 11) * (1.0 / 9007199254740992.0);
}

static double
rng_gaussian(Rng *rng, double sigma)
{
	double u1;
	double u2;

	do {
		u1 = rng_double(rng);
	} while (u1 <= 1e-12);
	u2 = rng_double(rng);
	return sigma * sqrt(-2.0 * log(u1)) * cos(2.0 * 3.14159265358979323846 * u2);
}

typedef struct {
	const char *expression;
	const char *output_path;
	double lo[MAX_VARS];
	double hi[MAX_VARS];
	int has_range[MAX_VARS];
	char *range_names[MAX_VARS];
	double range_lo[MAX_VARS];
	double range_hi[MAX_VARS];
	int n_named_ranges;
	double default_lo;
	double default_hi;
	int steps;
	long samples;
	double noise;
	uint64_t seed;
	int precision;
	int header;
	int quiet;
} Options;

static void
usage(const char *program)
{
	printf(
"gpgen - generate training data for the genetic programming solver.\n"
"\n"
"Usage: %s [options] <expression>\n"
"\n"
"The expression may use + - * / %% ^, parentheses, unary minus, the constants\n"
"pi and e, and the functions sin cos tan asin acos atan sinh cosh tanh exp\n"
"log log10 sqrt abs floor ceil round pow(a,b) min(a,b) max(a,b) atan2(a,b).\n"
"Any other identifier becomes an input variable, in order of first use.\n"
"\n"
"Options\n"
"  -o, --output FILE    write to FILE instead of standard output\n"
"      --range LO:HI    sampling range for every variable (default -1:1)\n"
"      --range V=LO:HI  sampling range for the variable named V\n"
"      --steps N        grid points per variable (default 21)\n"
"      --samples N      draw N uniform random points instead of a full grid\n"
"      --noise SIGMA    add Gaussian noise of this stddev to the target\n"
"      --seed N         seed for --samples and --noise (default 1)\n"
"      --precision N    digits printed after the decimal point (default 6)\n"
"      --no-header      omit the column name header line\n"
"      --quiet          do not echo the parsed expression\n"
"  -h, --help           show this message\n"
"\n"
"Examples\n"
"  %s --range -9:9 --steps 19 'x*x/2 + 1.5' > quadratic.dat\n"
"  %s --range 0:5 --steps 8 'w*h' > rectangle.dat\n"
"  %s --samples 200 --noise 0.05 --range -pi:pi 'sin(x)' > noisy_sine.dat\n",
	program, program, program, program);
}

static int
parse_long(const char *text, long *out)
{
	char *end = NULL;
	long value = strtol(text, &end, 10);

	if (end == text || *end != '\0')
		return 0;
	*out = value;
	return 1;
}

/* Accepts plain numbers plus the shorthands pi, -pi, e and -e. */
static int
parse_bound(const char *text, double *out)
{
	char *end = NULL;
	double sign = 1.0;
	double value;

	if (*text == '-') {
		sign = -1.0;
		text++;
	} else if (*text == '+') {
		text++;
	}

	if (strcmp(text, "pi") == 0) {
		*out = sign * 3.14159265358979323846;
		return 1;
	}
	if (strcmp(text, "e") == 0) {
		*out = sign * 2.71828182845904523536;
		return 1;
	}

	value = strtod(text, &end);
	if (end == text || *end != '\0')
		return 0;
	*out = sign * value;
	return 1;
}

/* Handles both "LO:HI" and "NAME=LO:HI". */
static int
parse_range(Options *opts, const char *spec, char *err, size_t errlen)
{
	char buf[128];
	char *equals;
	char *colon;
	char *name = NULL;
	double lo;
	double hi;

	if (strlen(spec) >= sizeof(buf)) {
		snprintf(err, errlen, "--range argument is too long");
		return -1;
	}
	strcpy(buf, spec);

	equals = strchr(buf, '=');
	if (equals != NULL) {
		*equals = '\0';
		name = buf;
		colon = strchr(equals + 1, ':');
		if (colon == NULL) {
			snprintf(err, errlen, "--range expects NAME=LO:HI");
			return -1;
		}
		*colon = '\0';
		if (!parse_bound(equals + 1, &lo) || !parse_bound(colon + 1, &hi)) {
			snprintf(err, errlen, "--range bounds must be numbers");
			return -1;
		}
	} else {
		colon = strchr(buf, ':');
		if (colon == NULL) {
			snprintf(err, errlen, "--range expects LO:HI or NAME=LO:HI");
			return -1;
		}
		*colon = '\0';
		if (!parse_bound(buf, &lo) || !parse_bound(colon + 1, &hi)) {
			snprintf(err, errlen, "--range bounds must be numbers");
			return -1;
		}
	}

	if (hi < lo) {
		snprintf(err, errlen, "--range lower bound exceeds the upper bound");
		return -1;
	}

	if (name == NULL) {
		opts->default_lo = lo;
		opts->default_hi = hi;
		return 0;
	}

	if (opts->n_named_ranges == MAX_VARS) {
		snprintf(err, errlen, "too many --range options");
		return -1;
	}
	opts->range_names[opts->n_named_ranges] = malloc(strlen(name) + 1);
	if (opts->range_names[opts->n_named_ranges] == NULL) {
		snprintf(err, errlen, "out of memory");
		return -1;
	}
	strcpy(opts->range_names[opts->n_named_ranges], name);
	opts->range_lo[opts->n_named_ranges] = lo;
	opts->range_hi[opts->n_named_ranges] = hi;
	opts->n_named_ranges++;
	return 0;
}

static void
options_defaults(Options *opts)
{
	memset(opts, 0, sizeof(*opts));
	opts->default_lo = -1.0;
	opts->default_hi = 1.0;
	opts->steps = 21;
	opts->samples = 0;
	opts->noise = 0.0;
	opts->seed = 1;
	opts->precision = 6;
	opts->header = 1;
}

static void
options_free(Options *opts)
{
	int i;

	for (i = 0; i < opts->n_named_ranges; i++)
		free(opts->range_names[i]);
}

int
main(int argc, char **argv)
{
	Options opts;
	Expr expr;
	Rng rng;
	FILE *out = stdout;
	char err[EXPR_ERRLEN];
	char format[32];
	double vars[MAX_VARS];
	long total_rows;
	int i;
	int status = EXIT_SUCCESS;

	options_defaults(&opts);

	for (i = 1; i < argc; i++) {
		const char *arg = argv[i];
		long value;

		if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
			usage(argv[0]);
			options_free(&opts);
			return EXIT_SUCCESS;
		} else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0) {
			if (++i >= argc)
				goto missing_value;
			opts.output_path = argv[i];
		} else if (strcmp(arg, "--range") == 0) {
			if (++i >= argc)
				goto missing_value;
			if (parse_range(&opts, argv[i], err, sizeof(err)) != 0) {
				fprintf(stderr, "gpgen: %s\n", err);
				options_free(&opts);
				return EXIT_FAILURE;
			}
		} else if (strcmp(arg, "--steps") == 0) {
			if (++i >= argc)
				goto missing_value;
			if (!parse_long(argv[i], &value) || value < 2) {
				fprintf(stderr, "gpgen: --steps needs an integer of at least 2\n");
				options_free(&opts);
				return EXIT_FAILURE;
			}
			opts.steps = (int)value;
		} else if (strcmp(arg, "--samples") == 0) {
			if (++i >= argc)
				goto missing_value;
			if (!parse_long(argv[i], &value) || value < 1) {
				fprintf(stderr, "gpgen: --samples needs a positive integer\n");
				options_free(&opts);
				return EXIT_FAILURE;
			}
			opts.samples = value;
		} else if (strcmp(arg, "--noise") == 0) {
			if (++i >= argc)
				goto missing_value;
			opts.noise = strtod(argv[i], NULL);
		} else if (strcmp(arg, "--seed") == 0) {
			if (++i >= argc)
				goto missing_value;
			if (strcmp(argv[i], "random") == 0)
				opts.seed = (uint64_t)time(NULL);
			else if (parse_long(argv[i], &value))
				opts.seed = (uint64_t)value;
			else
				goto bad_seed;
		} else if (strcmp(arg, "--precision") == 0) {
			if (++i >= argc)
				goto missing_value;
			if (!parse_long(argv[i], &value) || value < 0 || value > 17) {
				fprintf(stderr, "gpgen: --precision must be between 0 and 17\n");
				options_free(&opts);
				return EXIT_FAILURE;
			}
			opts.precision = (int)value;
		} else if (strcmp(arg, "--no-header") == 0) {
			opts.header = 0;
		} else if (strcmp(arg, "--quiet") == 0) {
			opts.quiet = 1;
		} else if (arg[0] == '-' && arg[1] != '\0') {
			fprintf(stderr, "gpgen: unknown option '%s' (try --help)\n", arg);
			options_free(&opts);
			return EXIT_FAILURE;
		} else {
			if (opts.expression != NULL) {
				fprintf(stderr,
				        "gpgen: more than one expression given; quote it as a single argument\n");
				options_free(&opts);
				return EXIT_FAILURE;
			}
			opts.expression = arg;
		}
		continue;

missing_value:
		fprintf(stderr, "gpgen: %s requires a value\n", argv[i - 1]);
		options_free(&opts);
		return EXIT_FAILURE;

bad_seed:
		fprintf(stderr, "gpgen: --seed expects an integer or 'random'\n");
		options_free(&opts);
		return EXIT_FAILURE;
	}

	if (opts.expression == NULL) {
		usage(argv[0]);
		options_free(&opts);
		return EXIT_FAILURE;
	}

	if (expr_parse(&expr, opts.expression, err, sizeof(err)) != 0) {
		fprintf(stderr, "gpgen: cannot parse the expression\n  %s\n  %s\n",
		        opts.expression, err);
		options_free(&opts);
		return EXIT_FAILURE;
	}

	if (expr.n_vars == 0) {
		fprintf(stderr, "gpgen: the expression has no variables, so there is nothing to sample\n");
		expr_free(&expr);
		options_free(&opts);
		return EXIT_FAILURE;
	}

	for (i = 0; i < expr.n_vars; i++) {
		int j;

		opts.lo[i] = opts.default_lo;
		opts.hi[i] = opts.default_hi;
		for (j = 0; j < opts.n_named_ranges; j++) {
			if (strcmp(opts.range_names[j], expr.var_names[i]) == 0) {
				opts.lo[i] = opts.range_lo[j];
				opts.hi[i] = opts.range_hi[j];
			}
		}
	}

	for (i = 0; i < opts.n_named_ranges; i++) {
		if (expr_var_index(&expr, opts.range_names[i]) < 0)
			fprintf(stderr, "gpgen: warning: --range names '%s', which the expression does not use\n",
			        opts.range_names[i]);
	}

	if (opts.samples > 0) {
		total_rows = opts.samples;
	} else {
		total_rows = 1;
		for (i = 0; i < expr.n_vars; i++) {
			if (total_rows > MAX_ROWS / opts.steps) {
				total_rows = MAX_ROWS + 1;
				break;
			}
			total_rows *= opts.steps;
		}
	}

	if (total_rows > MAX_ROWS) {
		fprintf(stderr,
		        "gpgen: %d variables at %d steps would produce more than %ld rows;\n"
		        "       lower --steps or use --samples N\n",
		        expr.n_vars, opts.steps, MAX_ROWS);
		expr_free(&expr);
		options_free(&opts);
		return EXIT_FAILURE;
	}

	if (opts.output_path != NULL) {
		out = fopen(opts.output_path, "w");
		if (out == NULL) {
			fprintf(stderr, "gpgen: cannot write to '%s'\n", opts.output_path);
			expr_free(&expr);
			options_free(&opts);
			return EXIT_FAILURE;
		}
	}

	if (!opts.quiet) {
		char *canonical = expr_to_string(&expr);

		fprintf(stderr, "gpgen: y = %s\n", canonical);
		fprintf(stderr, "gpgen: %ld rows over", total_rows);
		for (i = 0; i < expr.n_vars; i++)
			fprintf(stderr, " %s in [%g, %g]", expr.var_names[i], opts.lo[i], opts.hi[i]);
		fputc('\n', stderr);
		free(canonical);
	}

	rng_seed(&rng, opts.seed);
	snprintf(format, sizeof(format), "%%.%df", opts.precision);

	fprintf(out, "# generated by gpgen from: %s\n", opts.expression);
	if (opts.header) {
		for (i = 0; i < expr.n_vars; i++)
			fprintf(out, "%s ", expr.var_names[i]);
		fprintf(out, "y\n");
	}

	{
		long row;
		int indices[MAX_VARS];

		memset(indices, 0, sizeof(indices));

		for (row = 0; row < total_rows; row++) {
			double y;

			for (i = 0; i < expr.n_vars; i++) {
				if (opts.samples > 0) {
					vars[i] = opts.lo[i] +
					          rng_double(&rng) * (opts.hi[i] - opts.lo[i]);
				} else {
					double span = opts.hi[i] - opts.lo[i];

					vars[i] = opts.lo[i] +
					          span * (double)indices[i] / (double)(opts.steps - 1);
				}
			}

			y = expr_eval(&expr, vars);
			if (opts.noise > 0.0)
				y += rng_gaussian(&rng, opts.noise);

			if (!isfinite(y)) {
				fprintf(stderr, "gpgen: warning: skipping a row where the expression is undefined\n");
			} else {
				for (i = 0; i < expr.n_vars; i++) {
					fprintf(out, format, vars[i]);
					fputc(' ', out);
				}
				fprintf(out, format, y);
				fputc('\n', out);
			}

			/* Odometer over the grid, least significant variable last. */
			if (opts.samples == 0) {
				for (i = expr.n_vars - 1; i >= 0; i--) {
					if (++indices[i] < opts.steps)
						break;
					indices[i] = 0;
				}
			}
		}
	}

	if (out != stdout)
		fclose(out);
	expr_free(&expr);
	options_free(&opts);
	return status;
}
