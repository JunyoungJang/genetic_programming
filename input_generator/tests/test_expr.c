/*
 * Unit tests for the expression parser used by gpgen.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "expr.h"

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

/* Parses `text` and evaluates it with the supplied variable values. */
static double
eval_with(const char *text, const double *vars, int expect_vars)
{
	Expr expr;
	char err[EXPR_ERRLEN];
	double result;

	if (expr_parse(&expr, text, err, sizeof(err)) != 0) {
		checks_run++;
		checks_failed++;
		printf("    FAIL cannot parse '%s': %s\n", text, err);
		return NAN;
	}
	if (expect_vars >= 0)
		CHECK(expr.n_vars == expect_vars);
	result = expr_eval(&expr, vars);
	expr_free(&expr);
	return result;
}

static void
test_arithmetic_and_precedence(void)
{
	double vars[4] = { 2.0, 3.0, 0.0, 0.0 };

	CHECK_NEAR(eval_with("1 + 2 * 3", NULL, 0), 7.0, 1e-12);
	CHECK_NEAR(eval_with("(1 + 2) * 3", NULL, 0), 9.0, 1e-12);
	CHECK_NEAR(eval_with("10 - 4 - 3", NULL, 0), 3.0, 1e-12);
	CHECK_NEAR(eval_with("100 / 10 / 2", NULL, 0), 5.0, 1e-12);
	CHECK_NEAR(eval_with("2 ^ 3 ^ 2", NULL, 0), 512.0, 1e-12); /* right associative */
	/* Exponentiation binds tighter than unary minus, as in maths and Python. */
	CHECK_NEAR(eval_with("-2 ^ 2", NULL, 0), -4.0, 1e-12);
	CHECK_NEAR(eval_with("(-2) ^ 2", NULL, 0), 4.0, 1e-12);
	CHECK_NEAR(eval_with("7 % 3", NULL, 0), 1.0, 1e-12);
	CHECK_NEAR(eval_with("x * y", vars, 2), 6.0, 1e-12);
	CHECK_NEAR(eval_with("x * x / 2 + 1.5", vars, 1), 3.5, 1e-12);
}

static void
test_unary_minus(void)
{
	double vars[1] = { 4.0 };

	/* The legacy infix-to-postfix converter could not handle any of these. */
	CHECK_NEAR(eval_with("-3", NULL, 0), -3.0, 1e-12);
	CHECK_NEAR(eval_with("(x*(-2)-1)/2", vars, 1), -4.5, 1e-12);
	CHECK_NEAR(eval_with("--5", NULL, 0), 5.0, 1e-12);
	CHECK_NEAR(eval_with("3 - -2", NULL, 0), 5.0, 1e-12);
	CHECK_NEAR(eval_with("-x", vars, 1), -4.0, 1e-12);
}

static void
test_functions_and_constants(void)
{
	double vars[2] = { 0.0, 0.0 };

	CHECK_NEAR(eval_with("sin(0)", NULL, 0), 0.0, 1e-12);
	CHECK_NEAR(eval_with("cos(pi)", NULL, 0), -1.0, 1e-12);
	CHECK_NEAR(eval_with("log(e)", NULL, 0), 1.0, 1e-12);
	CHECK_NEAR(eval_with("sqrt(16)", NULL, 0), 4.0, 1e-12);
	CHECK_NEAR(eval_with("abs(0 - 7)", NULL, 0), 7.0, 1e-12);
	CHECK_NEAR(eval_with("pow(2, 10)", NULL, 0), 1024.0, 1e-12);
	CHECK_NEAR(eval_with("max(3, min(9, 5))", NULL, 0), 5.0, 1e-12);
	CHECK_NEAR(eval_with("exp(log(5))", NULL, 0), 5.0, 1e-9);

	vars[0] = 2.0;
	vars[1] = 3.0;
	CHECK_NEAR(eval_with("sin(a) * sin(a) + cos(a) * cos(a) + 0 * b", vars, 2),
	           1.0, 1e-12);
}

static void
test_variable_discovery(void)
{
	Expr expr;
	char err[EXPR_ERRLEN];

	CHECK(expr_parse(&expr, "b * a + b", err, sizeof(err)) == 0);
	CHECK(expr.n_vars == 2);
	CHECK(strcmp(expr.var_names[0], "b") == 0);
	CHECK(strcmp(expr.var_names[1], "a") == 0);
	CHECK(expr_var_index(&expr, "a") == 1);
	CHECK(expr_var_index(&expr, "zzz") == -1);
	expr_free(&expr);

	/* Function names must not be mistaken for variables. */
	CHECK(expr_parse(&expr, "sin(t) + cos(t)", err, sizeof(err)) == 0);
	CHECK(expr.n_vars == 1);
	CHECK(strcmp(expr.var_names[0], "t") == 0);
	expr_free(&expr);
}

static void
test_errors_are_reported(void)
{
	Expr expr;
	char err[EXPR_ERRLEN];

	CHECK(expr_parse(&expr, "1 +", err, sizeof(err)) != 0);
	CHECK(expr_parse(&expr, "(1 + 2", err, sizeof(err)) != 0);
	CHECK(expr_parse(&expr, "1 + 2)", err, sizeof(err)) != 0);
	CHECK(expr_parse(&expr, "frobnicate(2)", err, sizeof(err)) != 0);
	CHECK(strstr(err, "unknown function") != NULL);
	CHECK(expr_parse(&expr, "pow(2)", err, sizeof(err)) != 0);
	CHECK(expr_parse(&expr, "", err, sizeof(err)) != 0);
	CHECK(expr_parse(&expr, "x $ y", err, sizeof(err)) != 0);
	CHECK(strstr(err, "column") != NULL);
}

static void
test_canonical_rendering(void)
{
	Expr expr;
	char err[EXPR_ERRLEN];
	char *text;

	CHECK(expr_parse(&expr, "a*b+2", err, sizeof(err)) == 0);
	text = expr_to_string(&expr);
	CHECK(strcmp(text, "((a * b) + 2)") == 0);
	free(text);
	expr_free(&expr);

	CHECK(expr_parse(&expr, "-sin(x)", err, sizeof(err)) == 0);
	text = expr_to_string(&expr);
	CHECK(strcmp(text, "(-sin(x))") == 0);
	free(text);
	expr_free(&expr);
}

typedef struct {
	const char *name;
	void (*fn)(void);
} TestCase;

int
main(void)
{
	static const TestCase tests[] = {
		{ "arithmetic and precedence", test_arithmetic_and_precedence },
		{ "unary minus", test_unary_minus },
		{ "functions and constants", test_functions_and_constants },
		{ "variable discovery", test_variable_discovery },
		{ "parse errors are reported", test_errors_are_reported },
		{ "canonical rendering", test_canonical_rendering },
	};
	size_t count = sizeof(tests) / sizeof(tests[0]);
	size_t i;
	int failed_cases = 0;

	for (i = 0; i < count; i++) {
		int before = checks_failed;

		printf("  %-40s", tests[i].name);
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
