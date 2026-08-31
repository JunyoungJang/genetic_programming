#include "gp_function.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/*
 * Guard band around zero for the operations that are undefined there.
 * Anything closer to zero than this is treated as "no information", and the
 * primitive returns a neutral value instead of an infinity or a NaN.
 */
#define GP_EPSILON 1e-9

/* exp() overflows a double past ~709; clamp well before that. */
#define GP_EXP_LIMIT 32.0

static double fn_add(const double *a) { return a[0] + a[1]; }
static double fn_sub(const double *a) { return a[0] - a[1]; }
static double fn_mul(const double *a) { return a[0] * a[1]; }

static double
fn_div(const double *a)
{
	if (fabs(a[1]) < GP_EPSILON)
		return 1.0;
	return a[0] / a[1];
}

static double fn_min(const double *a) { return a[0] < a[1] ? a[0] : a[1]; }
static double fn_max(const double *a) { return a[0] > a[1] ? a[0] : a[1]; }
static double fn_neg(const double *a) { return -a[0]; }
static double fn_abs(const double *a) { return fabs(a[0]); }
static double fn_sqrt(const double *a) { return sqrt(fabs(a[0])); }

static double
fn_square(const double *a)
{
	double v = a[0] * a[0];

	return isfinite(v) ? v : 0.0;
}

static double
fn_exp(const double *a)
{
	double x = a[0];

	if (x > GP_EXP_LIMIT)
		x = GP_EXP_LIMIT;
	else if (x < -GP_EXP_LIMIT)
		x = -GP_EXP_LIMIT;
	return exp(x);
}

static double
fn_log(const double *a)
{
	double x = fabs(a[0]);

	if (x < GP_EPSILON)
		return 0.0;
	return log(x);
}

static double fn_sin(const double *a) { return sin(a[0]); }
static double fn_cos(const double *a) { return cos(a[0]); }
static double fn_tanh(const double *a) { return tanh(a[0]); }

static const GpFunction FUNCTIONS[GP_FN_COUNT] = {
	[GP_FN_ADD]    = { "add",    "+", 2, fn_add },
	[GP_FN_SUB]    = { "sub",    "-", 2, fn_sub },
	[GP_FN_MUL]    = { "mul",    "*", 2, fn_mul },
	[GP_FN_DIV]    = { "div",    "/", 2, fn_div },
	[GP_FN_MIN]    = { "min",    NULL, 2, fn_min },
	[GP_FN_MAX]    = { "max",    NULL, 2, fn_max },
	[GP_FN_NEG]    = { "neg",    NULL, 1, fn_neg },
	[GP_FN_ABS]    = { "abs",    NULL, 1, fn_abs },
	[GP_FN_SQRT]   = { "sqrt",   NULL, 1, fn_sqrt },
	[GP_FN_SQUARE] = { "square", NULL, 1, fn_square },
	[GP_FN_EXP]    = { "exp",    NULL, 1, fn_exp },
	[GP_FN_LOG]    = { "log",    NULL, 1, fn_log },
	[GP_FN_SIN]    = { "sin",    NULL, 1, fn_sin },
	[GP_FN_COS]    = { "cos",    NULL, 1, fn_cos },
	[GP_FN_TANH]   = { "tanh",   NULL, 1, fn_tanh },
};

const GpFunction *
gp_function(GpFunctionId id)
{
	if (id < 0 || id >= GP_FN_COUNT)
		return NULL;
	return &FUNCTIONS[id];
}

int
gp_function_lookup(const char *name)
{
	int i;

	for (i = 0; i < GP_FN_COUNT; i++) {
		if (strcmp(FUNCTIONS[i].name, name) == 0)
			return i;
	}
	return -1;
}

static void
set_clear(GpFunctionSet *set)
{
	set->count = 0;
	set->max_arity = 0;
}

static void
set_add(GpFunctionSet *set, GpFunctionId id)
{
	int i;

	for (i = 0; i < set->count; i++) {
		if (set->ids[i] == id)
			return;
	}
	set->ids[set->count++] = id;
	if (FUNCTIONS[id].arity > set->max_arity)
		set->max_arity = FUNCTIONS[id].arity;
}

void
gp_function_set_default(GpFunctionSet *set)
{
	set_clear(set);
	set_add(set, GP_FN_ADD);
	set_add(set, GP_FN_SUB);
	set_add(set, GP_FN_MUL);
	set_add(set, GP_FN_DIV);
}

int
gp_function_set_parse(GpFunctionSet *set, const char *spec, char *err, size_t errlen)
{
	char buf[512];
	char *token;
	char *save = NULL;

	if (strlen(spec) >= sizeof(buf)) {
		snprintf(err, errlen, "function set specification is too long");
		return -1;
	}
	strcpy(buf, spec);
	set_clear(set);

	for (token = strtok_r(buf, ",", &save); token != NULL;
	     token = strtok_r(NULL, ",", &save)) {
		int id;

		while (*token == ' ' || *token == '\t')
			token++;
		if (*token == '\0')
			continue;

		id = gp_function_lookup(token);
		if (id < 0) {
			snprintf(err, errlen, "unknown primitive '%s'", token);
			return -1;
		}
		set_add(set, (GpFunctionId)id);
	}

	if (set->count == 0) {
		snprintf(err, errlen, "function set is empty");
		return -1;
	}
	return 0;
}

void
gp_function_set_describe(const GpFunctionSet *set, char *buf, size_t buflen)
{
	size_t used = 0;
	int i;

	if (buflen == 0)
		return;
	buf[0] = '\0';

	for (i = 0; i < set->count && used + 1 < buflen; i++) {
		const char *name = FUNCTIONS[set->ids[i]].name;
		int written = snprintf(buf + used, buflen - used, "%s%s",
		                       i == 0 ? "" : ",", name);

		if (written < 0)
			return;
		used += (size_t)written;
	}
}
