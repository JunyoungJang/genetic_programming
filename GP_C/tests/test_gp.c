/*
 * Unit tests for the genetic programming library.
 *
 * Deliberately dependency-free: build with `make test`.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_config.h"
#include "gp_dataset.h"
#include "gp_engine.h"
#include "gp_function.h"
#include "gp_rng.h"
#include "gp_simplify.h"
#include "gp_tree.h"

static int checks_run;
static int checks_failed;

#define CHECK(cond)                                                          \
	do {                                                                 \
		checks_run++;                                                \
		if (!(cond)) {                                               \
			checks_failed++;                                     \
			printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		}                                                            \
	} while (0)

#define CHECK_NEAR(actual, expected, tol)                                    \
	do {                                                                 \
		double a_ = (actual);                                        \
		double e_ = (expected);                                      \
		checks_run++;                                                \
		if (!(fabs(a_ - e_) <= (tol))) {                             \
			checks_failed++;                                     \
			printf("    FAIL %s:%d: %s == %g, expected %g\n",    \
			       __FILE__, __LINE__, #actual, a_, e_);         \
		}                                                            \
	} while (0)

static const char *TMP_DATASET = "build/_test_dataset.dat";

/* ------------------------------------------------------------------ */

static void
test_rng_is_reproducible(void)
{
	GpRng a;
	GpRng b;
	int i;

	gp_rng_seed(&a, 42);
	gp_rng_seed(&b, 42);
	for (i = 0; i < 64; i++)
		CHECK(gp_rng_u32(&a) == gp_rng_u32(&b));

	gp_rng_seed(&b, 43);
	CHECK(gp_rng_u32(&a) != gp_rng_u32(&b));
}

/*
 * The Java engine uses the same PCG32 construction and pins the same values,
 * so drift in either implementation shows up in both test suites.
 */
static void
test_rng_matches_reference(void)
{
	static const int32_t EXPECTED[] = {
		-881621216, -786293727, -754300823, -1876572578,
		-815464823, 1971234469, 1351393083, 267883417,
	};
	GpRng rng;
	double first;
	double second;
	size_t i;

	gp_rng_seed(&rng, 42);
	for (i = 0; i < sizeof(EXPECTED) / sizeof(EXPECTED[0]); i++)
		CHECK((int32_t)gp_rng_u32(&rng) == EXPECTED[i]);

	gp_rng_seed(&rng, 7);
	first = gp_rng_double(&rng);
	second = gp_rng_double(&rng);
	CHECK_NEAR(first, 0.045860798136809766, 1e-15);
	CHECK_NEAR(second, 0.97260743096213009, 1e-15);
}

static void
test_rng_ranges(void)
{
	GpRng rng;
	int seen_zero = 0;
	int seen_two = 0;
	int i;

	gp_rng_seed(&rng, 7);
	for (i = 0; i < 5000; i++) {
		uint32_t v = gp_rng_below(&rng, 3);
		double d = gp_rng_double(&rng);
		double r = gp_rng_range(&rng, -2.0, 5.0);

		CHECK(v < 3);
		if (v == 0)
			seen_zero = 1;
		if (v == 2)
			seen_two = 1;
		CHECK(d >= 0.0 && d < 1.0);
		CHECK(r >= -2.0 && r < 5.0);
	}
	CHECK(seen_zero && seen_two);
	CHECK(gp_rng_below(&rng, 1) == 0);
	CHECK(gp_rng_below(&rng, 0) == 0);
}

static void
test_protected_primitives(void)
{
	double args[2];

	args[0] = 3.0;
	args[1] = 0.0;
	CHECK_NEAR(gp_function(GP_FN_DIV)->apply(args), 1.0, 0);

	args[1] = 2.0;
	CHECK_NEAR(gp_function(GP_FN_DIV)->apply(args), 1.5, 1e-12);

	args[0] = 0.0;
	CHECK_NEAR(gp_function(GP_FN_LOG)->apply(args), 0.0, 0);

	args[0] = -4.0;
	CHECK_NEAR(gp_function(GP_FN_SQRT)->apply(args), 2.0, 1e-12);

	args[0] = 1e9;
	CHECK(isfinite(gp_function(GP_FN_EXP)->apply(args)));
}

static void
test_function_set_parsing(void)
{
	GpFunctionSet set;
	char err[128];
	char described[128];

	CHECK(gp_function_set_parse(&set, "add,mul,sin", err, sizeof(err)) == 0);
	CHECK(set.count == 3);
	CHECK(set.max_arity == 2);
	gp_function_set_describe(&set, described, sizeof(described));
	CHECK(strcmp(described, "add,mul,sin") == 0);

	/* Duplicates collapse, unknown names are rejected. */
	CHECK(gp_function_set_parse(&set, "add,add,add", err, sizeof(err)) == 0);
	CHECK(set.count == 1);
	CHECK(gp_function_set_parse(&set, "add,frobnicate", err, sizeof(err)) != 0);
	CHECK(gp_function_set_parse(&set, "", err, sizeof(err)) != 0);
	CHECK(gp_function_lookup("div") == GP_FN_DIV);
	CHECK(gp_function_lookup("nope") == -1);
}

/* Builds (x0 * x0) + 3 */
static GpNode *
build_square_plus_three(void)
{
	GpNode *root = gp_node_func(GP_FN_ADD);
	GpNode *mul = gp_node_func(GP_FN_MUL);

	mul->child[0] = gp_node_var(0);
	mul->child[1] = gp_node_var(0);
	root->child[0] = mul;
	root->child[1] = gp_node_const(3.0);
	return root;
}

static void
test_tree_basics(void)
{
	GpNode *tree = build_square_plus_three();
	GpNode *copy;
	double vars[1];

	CHECK(gp_tree_size(tree) == 5);
	CHECK(gp_tree_depth(tree) == 2);
	CHECK(gp_tree_count(tree, GP_SELECT_INTERNAL) == 2);
	CHECK(gp_tree_count(tree, GP_SELECT_LEAF) == 3);

	vars[0] = 4.0;
	CHECK_NEAR(gp_tree_eval(tree, vars), 19.0, 1e-12);
	vars[0] = -2.0;
	CHECK_NEAR(gp_tree_eval(tree, vars), 7.0, 1e-12);

	copy = gp_tree_clone(tree);
	CHECK(gp_tree_equal(tree, copy));
	CHECK(copy->child[0] != tree->child[0]); /* a deep copy, not an alias */
	copy->child[1]->value = 9.0;
	CHECK(!gp_tree_equal(tree, copy));

	gp_tree_free(copy);
	gp_tree_free(tree);
}

static void
test_tree_rendering(void)
{
	GpNode *tree = build_square_plus_three();
	char *names[1];
	char *text;

	text = gp_tree_to_string(tree, NULL);
	CHECK(strcmp(text, "((x0 * x0) + 3)") == 0);
	free(text);

	names[0] = (char *)"temp";
	text = gp_tree_to_string(tree, names);
	CHECK(strcmp(text, "((temp * temp) + 3)") == 0);
	free(text);

	gp_tree_free(tree);
}

static void
test_slot_selection(void)
{
	GpNode *tree = build_square_plus_three();
	GpNode **slot;
	int i;
	int leaves_found = 0;

	/* Preorder: add, mul, x0, x0, 3 */
	slot = gp_tree_slot(&tree, 0, GP_SELECT_ANY);
	CHECK(slot == &tree);
	slot = gp_tree_slot(&tree, 4, GP_SELECT_ANY);
	CHECK(slot != NULL && (*slot)->kind == GP_NODE_CONST);
	CHECK(gp_tree_slot(&tree, 5, GP_SELECT_ANY) == NULL);

	for (i = 0; i < gp_tree_count(tree, GP_SELECT_LEAF); i++) {
		slot = gp_tree_slot(&tree, i, GP_SELECT_LEAF);
		CHECK(slot != NULL && gp_node_is_leaf(*slot));
		leaves_found++;
	}
	CHECK(leaves_found == 3);

	/* Splicing through a slot must also work for the root itself. */
	slot = gp_tree_slot(&tree, 0, GP_SELECT_ANY);
	gp_tree_free(*slot);
	*slot = gp_node_const(1.0);
	CHECK(tree->kind == GP_NODE_CONST);
	CHECK(gp_tree_size(tree) == 1);

	gp_tree_free(tree);
}

static void
test_random_slot_reaches_every_node(void)
{
	GpNode *tree = build_square_plus_three();
	GpRng rng;
	int hits[5] = { 0, 0, 0, 0, 0 };
	int i;

	gp_rng_seed(&rng, 11);
	for (i = 0; i < 4000; i++) {
		GpNode **slot = gp_tree_random_slot(&tree, &rng, 0.0);
		int j;

		for (j = 0; j < 5; j++) {
			GpNode **candidate = gp_tree_slot(&tree, j, GP_SELECT_ANY);

			if (candidate == slot) {
				hits[j]++;
				break;
			}
		}
	}
	for (i = 0; i < 5; i++)
		CHECK(hits[i] > 0);

	gp_tree_free(tree);
}

static void
test_random_trees_respect_depth(void)
{
	GpFunctionSet set;
	GpTreeFactory factory;
	GpRng rng;
	int i;

	gp_function_set_default(&set);
	factory.fset = &set;
	factory.n_vars = 2;
	factory.const_min = -5.0;
	factory.const_max = 5.0;
	factory.const_prob = 0.4;
	factory.integer_constants = 0;

	gp_rng_seed(&rng, 99);
	for (i = 0; i < 300; i++) {
		GpNode *full = gp_tree_full(&factory, &rng, 4);
		GpNode *grown = gp_tree_grow(&factory, &rng, 4);
		GpNode *ramped = gp_tree_ramped(&factory, &rng, 2, 5);

		CHECK(gp_tree_depth(full) == 4);
		CHECK(gp_tree_depth(grown) <= 4);
		CHECK(gp_tree_depth(ramped) <= 5);

		gp_tree_free(full);
		gp_tree_free(grown);
		gp_tree_free(ramped);
	}
}

static void
test_simplify(void)
{
	GpNode *tree;
	GpNode *inner;
	char *text;

	/* (x0 * 1) + 0  ->  x0 */
	tree = gp_node_func(GP_FN_ADD);
	inner = gp_node_func(GP_FN_MUL);
	inner->child[0] = gp_node_var(0);
	inner->child[1] = gp_node_const(1.0);
	tree->child[0] = inner;
	tree->child[1] = gp_node_const(0.0);
	tree = gp_simplify(tree);
	CHECK(tree->kind == GP_NODE_VAR && tree->index == 0);
	gp_tree_free(tree);

	/* x0 - x0  ->  0 */
	tree = gp_node_func(GP_FN_SUB);
	tree->child[0] = gp_node_var(0);
	tree->child[1] = gp_node_var(0);
	tree = gp_simplify(tree);
	CHECK(tree->kind == GP_NODE_CONST);
	CHECK_NEAR(tree->value, 0.0, 0);
	gp_tree_free(tree);

	/* x0 / x0  ->  1, which holds for protected division too */
	tree = gp_node_func(GP_FN_DIV);
	tree->child[0] = gp_node_var(0);
	tree->child[1] = gp_node_var(0);
	tree = gp_simplify(tree);
	CHECK(tree->kind == GP_NODE_CONST);
	CHECK_NEAR(tree->value, 1.0, 0);
	gp_tree_free(tree);

	/* 2 * 3 folds to 6 */
	tree = gp_node_func(GP_FN_MUL);
	tree->child[0] = gp_node_const(2.0);
	tree->child[1] = gp_node_const(3.0);
	tree = gp_simplify(tree);
	CHECK(tree->kind == GP_NODE_CONST);
	CHECK_NEAR(tree->value, 6.0, 1e-12);
	gp_tree_free(tree);

	/* Simplification must not change what the program computes. */
	tree = build_square_plus_three();
	tree = gp_simplify(tree);
	text = gp_tree_to_string(tree, NULL);
	CHECK(strcmp(text, "((x0 * x0) + 3)") == 0);
	free(text);
	gp_tree_free(tree);
}

static void
test_simplify_preserves_semantics(void)
{
	GpFunctionSet set;
	GpTreeFactory factory;
	GpRng rng;
	char err[128];
	int i;

	CHECK(gp_function_set_parse(&set, "add,sub,mul,div,neg,abs,min,max", err,
	                            sizeof(err)) == 0);
	factory.fset = &set;
	factory.n_vars = 1;
	factory.const_min = -3.0;
	factory.const_max = 3.0;
	factory.const_prob = 0.5;
	factory.integer_constants = 1;

	gp_rng_seed(&rng, 2024);
	for (i = 0; i < 400; i++) {
		GpNode *tree = gp_tree_ramped(&factory, &rng, 2, 5);
		GpNode *simplified = gp_simplify(gp_tree_clone(tree));
		int step;

		for (step = -20; step <= 20; step++) {
			double vars[1];

			vars[0] = step * 0.37;
			CHECK_NEAR(gp_tree_eval(simplified, vars),
			           gp_tree_eval(tree, vars), 1e-9);
		}
		CHECK(gp_tree_size(simplified) <= gp_tree_size(tree));

		gp_tree_free(simplified);
		gp_tree_free(tree);
	}
}

/* ------------------------------------------------------------------ */

static int
write_file(const char *path, const char *contents)
{
	FILE *fp = fopen(path, "w");

	if (fp == NULL)
		return -1;
	fputs(contents, fp);
	fclose(fp);
	return 0;
}

static void
test_dataset_loading(void)
{
	GpDataset ds;
	char err[256];

	CHECK(write_file(TMP_DATASET,
	                 "# a comment\n"
	                 "\n"
	                 "width, height, area\n"
	                 "1, 2, 2\n"
	                 "3 4 12   # trailing comment\n"
	                 "-1.5;2;-3\n") == 0);

	CHECK(gp_dataset_load(&ds, TMP_DATASET, err, sizeof(err)) == 0);
	CHECK(ds.n_rows == 3);
	CHECK(ds.n_vars == 2);
	CHECK(strcmp(ds.var_names[0], "width") == 0);
	CHECK(strcmp(ds.var_names[1], "height") == 0);
	CHECK(strcmp(ds.target_name, "area") == 0);
	CHECK_NEAR(gp_dataset_row(&ds, 1)[0], 3.0, 0);
	CHECK_NEAR(gp_dataset_row(&ds, 1)[1], 4.0, 0);
	CHECK_NEAR(ds.y[1], 12.0, 0);
	CHECK_NEAR(gp_dataset_row(&ds, 2)[0], -1.5, 0);
	CHECK_NEAR(ds.y[2], -3.0, 0);
	gp_dataset_free(&ds);

	/* Without a header the variables fall back to x0, x1, ... */
	CHECK(write_file(TMP_DATASET, "1 2\n3 4\n") == 0);
	CHECK(gp_dataset_load(&ds, TMP_DATASET, err, sizeof(err)) == 0);
	CHECK(ds.n_vars == 1);
	CHECK(strcmp(ds.var_names[0], "x0") == 0);
	CHECK(strcmp(ds.target_name, "y") == 0);
	gp_dataset_free(&ds);

	/* Ragged rows, empty files and missing files are reported, not ignored. */
	CHECK(write_file(TMP_DATASET, "1 2\n3 4 5\n") == 0);
	CHECK(gp_dataset_load(&ds, TMP_DATASET, err, sizeof(err)) != 0);
	CHECK(strstr(err, "columns") != NULL);

	CHECK(write_file(TMP_DATASET, "# nothing here\n") == 0);
	CHECK(gp_dataset_load(&ds, TMP_DATASET, err, sizeof(err)) != 0);

	CHECK(write_file(TMP_DATASET, "1 oops\n") == 0);
	CHECK(gp_dataset_load(&ds, TMP_DATASET, err, sizeof(err)) != 0);
	CHECK(strstr(err, "not a number") != NULL);

	CHECK(gp_dataset_load(&ds, "definitely/not/here.dat", err, sizeof(err)) != 0);

	remove(TMP_DATASET);
}

static void
test_dataset_split(void)
{
	GpDataset src;
	GpDataset train;
	GpDataset test;
	GpRng rng;
	double seen = 0.0;
	int i;

	gp_dataset_init(&src);
	src.n_rows = 10;
	src.n_vars = 1;
	src.x = calloc(10, sizeof(*src.x));
	src.y = calloc(10, sizeof(*src.y));
	src.var_names = calloc(1, sizeof(*src.var_names));
	src.var_names[0] = strdup("x0");
	src.target_name = strdup("y");
	for (i = 0; i < 10; i++) {
		src.x[i] = i;
		src.y[i] = i * 2;
	}

	gp_rng_seed(&rng, 5);
	CHECK(gp_dataset_split(&src, 0.7, &rng, &train, &test) == 0);
	CHECK(train.n_rows == 7);
	CHECK(test.n_rows == 3);
	CHECK(train.n_vars == 1 && test.n_vars == 1);

	/* Every original row must survive exactly once, in one side or the other. */
	for (i = 0; i < train.n_rows; i++) {
		CHECK_NEAR(train.y[i], train.x[i] * 2.0, 1e-12);
		seen += train.x[i];
	}
	for (i = 0; i < test.n_rows; i++) {
		CHECK_NEAR(test.y[i], test.x[i] * 2.0, 1e-12);
		seen += test.x[i];
	}
	CHECK_NEAR(seen, 45.0, 1e-12);

	gp_dataset_free(&train);
	gp_dataset_free(&test);

	/* A fraction of 1 keeps everything for training. */
	CHECK(gp_dataset_split(&src, 1.0, &rng, &train, &test) == 0);
	CHECK(train.n_rows == 10);
	CHECK(test.n_rows == 0);
	gp_dataset_free(&train);
	gp_dataset_free(&test);
	gp_dataset_free(&src);
}

static void
test_config_parsing(void)
{
	GpConfig cfg;
	char err[256];
	char *ok_argv[] = { (char *)"gp", (char *)"--pop-size", (char *)"250",
	                    (char *)"--metric", (char *)"mae",
	                    (char *)"--functions", (char *)"add,sin",
	                    (char *)"--linear-scaling", (char *)"data.dat" };
	char *bad_argv[] = { (char *)"gp", (char *)"--pop-size", (char *)"nope" };
	char *unknown_argv[] = { (char *)"gp", (char *)"--wat" };
	char *missing_argv[] = { (char *)"gp", (char *)"--pop-size" };

	CHECK(gp_config_parse(&cfg, 9, ok_argv, err, sizeof(err)) == 0);
	CHECK(cfg.pop_size == 250);
	CHECK(cfg.metric == GP_METRIC_MAE);
	CHECK(cfg.fset.count == 2);
	CHECK(cfg.linear_scaling == 1);
	CHECK(strcmp(cfg.dataset_path, "data.dat") == 0);
	CHECK(gp_config_validate(&cfg, err, sizeof(err)) == 0);

	CHECK(gp_config_parse(&cfg, 3, bad_argv, err, sizeof(err)) != 0);
	CHECK(gp_config_parse(&cfg, 2, unknown_argv, err, sizeof(err)) != 0);
	CHECK(gp_config_parse(&cfg, 2, missing_argv, err, sizeof(err)) != 0);

	/* Validation catches combinations the parser cannot. */
	gp_config_defaults(&cfg);
	cfg.dataset_path = "data.dat";
	cfg.crossover_rate = 0.9;
	cfg.subtree_mutation_rate = 0.9;
	CHECK(gp_config_validate(&cfg, err, sizeof(err)) != 0);

	gp_config_defaults(&cfg);
	CHECK(gp_config_validate(&cfg, err, sizeof(err)) != 0); /* no dataset */

	gp_config_defaults(&cfg);
	cfg.dataset_path = "data.dat";
	cfg.init_max_depth = cfg.max_depth + 1;
	CHECK(gp_config_validate(&cfg, err, sizeof(err)) != 0);
}

static void
test_evaluate_error(void)
{
	GpDataset ds;
	GpNode *tree;
	int i;

	gp_dataset_init(&ds);
	ds.n_rows = 3;
	ds.n_vars = 1;
	ds.x = calloc(3, sizeof(*ds.x));
	ds.y = calloc(3, sizeof(*ds.y));
	for (i = 0; i < 3; i++) {
		ds.x[i] = i;
		ds.y[i] = i * i + 3;
	}

	tree = build_square_plus_three();
	CHECK_NEAR(gp_evaluate_error(tree, &ds, GP_METRIC_MAE, 0.0, 1.0), 0.0, 1e-12);
	CHECK_NEAR(gp_evaluate_error(tree, &ds, GP_METRIC_RMSE, 0.0, 1.0), 0.0, 1e-12);
	/* Shifting every prediction by 1 gives an RMSE of exactly 1. */
	CHECK_NEAR(gp_evaluate_error(tree, &ds, GP_METRIC_RMSE, 1.0, 1.0), 1.0, 1e-12);
	CHECK(isnan(gp_evaluate_error(tree, NULL, GP_METRIC_MAE, 0.0, 1.0)));

	gp_tree_free(tree);
	free(ds.x);
	free(ds.y);
}

/* Builds y = x*x + 3 over the integers in [-9, 9]. */
static void
make_quadratic(GpDataset *ds)
{
	int i;

	gp_dataset_init(ds);
	ds->n_rows = 19;
	ds->n_vars = 1;
	ds->x = calloc(19, sizeof(*ds->x));
	ds->y = calloc(19, sizeof(*ds->y));
	ds->var_names = calloc(1, sizeof(*ds->var_names));
	ds->var_names[0] = strdup("x0");
	ds->target_name = strdup("y");
	for (i = 0; i < 19; i++) {
		double x = i - 9;

		ds->x[i] = x;
		ds->y[i] = x * x + 3.0;
	}
}

static void
test_search_solves_a_quadratic(void)
{
	GpConfig cfg;
	GpDataset ds;
	GpRunResult result;

	gp_config_defaults(&cfg);
	cfg.dataset_path = "<memory>";
	cfg.pop_size = 400;
	cfg.generations = 60;
	cfg.report_every = 0;
	cfg.target_error = 1e-6;
	cfg.integer_constants = 1;

	make_quadratic(&ds);
	CHECK(gp_run(&cfg, &ds, NULL, 12345, &result, NULL) == 0);
	CHECK(result.solved == 1);
	CHECK(result.train_error <= cfg.target_error);
	CHECK(result.best != NULL);
	CHECK(gp_tree_depth(result.best) <= cfg.max_depth);

	gp_run_result_free(&result);
	gp_dataset_free(&ds);
}

static void
test_runs_are_reproducible(void)
{
	GpConfig cfg;
	GpDataset ds;
	GpRunResult a;
	GpRunResult b;

	gp_config_defaults(&cfg);
	cfg.dataset_path = "<memory>";
	cfg.pop_size = 120;
	cfg.generations = 12;
	cfg.report_every = 0;
	cfg.target_error = 0.0; /* never terminate early */

	make_quadratic(&ds);
	CHECK(gp_run(&cfg, &ds, NULL, 777, &a, NULL) == 0);
	CHECK(gp_run(&cfg, &ds, NULL, 777, &b, NULL) == 0);
	CHECK(a.generations_used == b.generations_used);
	CHECK_NEAR(a.train_error, b.train_error, 0.0);
	CHECK(gp_tree_equal(a.best, b.best));

	gp_run_result_free(&b);
	CHECK(gp_run(&cfg, &ds, NULL, 778, &b, NULL) == 0);
	CHECK(!gp_tree_equal(a.best, b.best) || a.train_error != b.train_error);

	gp_run_result_free(&a);
	gp_run_result_free(&b);
	gp_dataset_free(&ds);
}

static void
test_depth_ceiling_is_enforced(void)
{
	GpConfig cfg;
	GpDataset ds;
	GpRunResult result;

	gp_config_defaults(&cfg);
	cfg.dataset_path = "<memory>";
	cfg.pop_size = 100;
	cfg.generations = 25;
	cfg.report_every = 0;
	cfg.target_error = 0.0;
	cfg.max_depth = 5;
	cfg.init_max_depth = 4;

	make_quadratic(&ds);
	CHECK(gp_run(&cfg, &ds, NULL, 4242, &result, NULL) == 0);
	CHECK(gp_tree_depth(result.best) <= cfg.max_depth);

	gp_run_result_free(&result);
	gp_dataset_free(&ds);
}

static void
test_linear_scaling_helps_a_scaled_target(void)
{
	GpConfig cfg;
	GpDataset ds;
	GpRunResult plain;
	GpRunResult scaled;
	int i;

	/* y = 1000 * x^2: the right shape needs an awkward constant without scaling. */
	gp_dataset_init(&ds);
	ds.n_rows = 19;
	ds.n_vars = 1;
	ds.x = calloc(19, sizeof(*ds.x));
	ds.y = calloc(19, sizeof(*ds.y));
	for (i = 0; i < 19; i++) {
		double x = i - 9;

		ds.x[i] = x;
		ds.y[i] = 1000.0 * x * x;
	}

	gp_config_defaults(&cfg);
	cfg.dataset_path = "<memory>";
	cfg.pop_size = 300;
	cfg.generations = 30;
	cfg.report_every = 0;
	cfg.target_error = 1e-6;

	CHECK(gp_run(&cfg, &ds, NULL, 31337, &plain, NULL) == 0);
	cfg.linear_scaling = 1;
	CHECK(gp_run(&cfg, &ds, NULL, 31337, &scaled, NULL) == 0);
	CHECK(scaled.train_error <= plain.train_error);

	gp_run_result_free(&plain);
	gp_run_result_free(&scaled);
	gp_dataset_free(&ds);
}

/* ------------------------------------------------------------------ */

typedef struct {
	const char *name;
	void (*fn)(void);
} TestCase;

int
main(void)
{
	static const TestCase tests[] = {
		{ "rng is reproducible", test_rng_is_reproducible },
		{ "rng matches the Java implementation", test_rng_matches_reference },
		{ "rng respects its ranges", test_rng_ranges },
		{ "primitives are protected", test_protected_primitives },
		{ "function set parsing", test_function_set_parsing },
		{ "tree construction and evaluation", test_tree_basics },
		{ "tree rendering", test_tree_rendering },
		{ "slot selection and splicing", test_slot_selection },
		{ "random slots reach every node", test_random_slot_reaches_every_node },
		{ "random trees respect depth limits", test_random_trees_respect_depth },
		{ "simplification rules", test_simplify },
		{ "simplification preserves semantics", test_simplify_preserves_semantics },
		{ "dataset loading", test_dataset_loading },
		{ "dataset splitting", test_dataset_split },
		{ "config parsing and validation", test_config_parsing },
		{ "error metrics", test_evaluate_error },
		{ "search solves a quadratic", test_search_solves_a_quadratic },
		{ "runs are reproducible", test_runs_are_reproducible },
		{ "depth ceiling is enforced", test_depth_ceiling_is_enforced },
		{ "linear scaling helps a scaled target",
		  test_linear_scaling_helps_a_scaled_target },
	};
	size_t count = sizeof(tests) / sizeof(tests[0]);
	size_t i;
	int failed_cases = 0;

	for (i = 0; i < count; i++) {
		int before = checks_failed;

		printf("  %-46s", tests[i].name);
		fflush(stdout);
		tests[i].fn();
		if (checks_failed == before) {
			printf(" ok\n");
		} else {
			printf(" FAILED\n");
			failed_cases++;
		}
	}

	printf("\n%zu test cases, %d checks, %d failures\n",
	       count, checks_run, checks_failed);
	return failed_cases == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
