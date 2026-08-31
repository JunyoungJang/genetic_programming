/*
 * The primitive function set available to evolved programs.
 *
 * Every primitive is "protected": it must return a finite double for any
 * finite input so that a single division by zero cannot poison an entire
 * run.  Which primitives take part in a run is chosen at startup via
 * GpFunctionSet.
 */
#ifndef GP_FUNCTION_H
#define GP_FUNCTION_H

#include <stddef.h>

#define GP_MAX_ARITY 2

typedef enum {
	GP_FN_ADD = 0,
	GP_FN_SUB,
	GP_FN_MUL,
	GP_FN_DIV,
	GP_FN_MIN,
	GP_FN_MAX,
	GP_FN_NEG,
	GP_FN_ABS,
	GP_FN_SQRT,
	GP_FN_SQUARE,
	GP_FN_EXP,
	GP_FN_LOG,
	GP_FN_SIN,
	GP_FN_COS,
	GP_FN_TANH,
	GP_FN_COUNT
} GpFunctionId;

typedef struct {
	const char *name;   /* identifier accepted by --functions */
	const char *symbol; /* infix symbol, NULL when printed as a call */
	int arity;
	double (*apply)(const double *args);
} GpFunction;

const GpFunction *gp_function(GpFunctionId id);

/* Returns the id, or -1 when `name` is not a known primitive. */
int gp_function_lookup(const char *name);

typedef struct {
	GpFunctionId ids[GP_FN_COUNT];
	int count;
	int max_arity;
} GpFunctionSet;

void gp_function_set_default(GpFunctionSet *set);

/*
 * Parses a comma separated primitive list such as "add,sub,mul,div,sin".
 * Returns 0 on success, -1 on failure (with a message in `err`).
 */
int gp_function_set_parse(GpFunctionSet *set, const char *spec, char *err, size_t errlen);

void gp_function_set_describe(const GpFunctionSet *set, char *buf, size_t buflen);

#endif /* GP_FUNCTION_H */
