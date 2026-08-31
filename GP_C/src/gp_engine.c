#include "gp_engine.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Error assigned to a program whose output cannot be scored. */
#define GP_HUGE_ERROR 1e12

/* Residuals are clamped before squaring so the metric cannot overflow. */
#define GP_RESIDUAL_CLAMP 1e6

/* How many times an operator retries before giving up on the depth limit. */
#define GP_OPERATOR_ATTEMPTS 8

typedef struct {
	const GpConfig *cfg;
	const GpDataset *train;
	GpRng rng;
	GpTreeFactory factory;
	GpIndividual *pop;
	GpIndividual *next;
	GpIndividual **sorted;
	double *pred;
} Engine;

void
gp_run_result_init(GpRunResult *result)
{
	memset(result, 0, sizeof(*result));
	result->scale_b = 1.0;
	result->test_error = NAN;
}

void
gp_run_result_free(GpRunResult *result)
{
	if (result == NULL)
		return;
	gp_tree_free(result->best);
	free(result->history);
	gp_run_result_init(result);
}

static double
clamp_residual(double value)
{
	if (!isfinite(value))
		return GP_RESIDUAL_CLAMP;
	if (value > GP_RESIDUAL_CLAMP)
		return GP_RESIDUAL_CLAMP;
	if (value < -GP_RESIDUAL_CLAMP)
		return -GP_RESIDUAL_CLAMP;
	return value;
}

static double
finish_metric(double total, int n, GpMetric metric)
{
	double value = total / (double)n;

	if (metric == GP_METRIC_RMSE)
		value = sqrt(value);
	return isfinite(value) ? value : GP_HUGE_ERROR;
}

double
gp_evaluate_error(const GpNode *root, const GpDataset *data, GpMetric metric,
                  double scale_a, double scale_b)
{
	double total = 0.0;
	int i;

	if (root == NULL || data == NULL || data->n_rows == 0)
		return NAN;

	for (i = 0; i < data->n_rows; i++) {
		double raw = gp_tree_eval(root, gp_dataset_row(data, i));
		double residual = clamp_residual(scale_a + scale_b * raw - data->y[i]);

		total += (metric == GP_METRIC_MAE) ? fabs(residual) : residual * residual;
	}

	return finish_metric(total, data->n_rows, metric);
}

/*
 * Keijzer's linear scaling: before scoring, fit the best a and b for
 * y ~ a + b * program.  A program with the right shape but the wrong
 * amplitude then scores well instead of being discarded, which is often
 * the difference between finding a solution and stalling.
 */
static void
fit_linear_scaling(const double *pred, const double *y, int n, double *out_a, double *out_b)
{
	double mean_p = 0.0;
	double mean_y = 0.0;
	double cov = 0.0;
	double var = 0.0;
	int i;

	for (i = 0; i < n; i++) {
		mean_p += pred[i];
		mean_y += y[i];
	}
	mean_p /= (double)n;
	mean_y /= (double)n;

	for (i = 0; i < n; i++) {
		double dp = pred[i] - mean_p;

		cov += dp * (y[i] - mean_y);
		var += dp * dp;
	}

	if (var > 1e-12 && isfinite(cov) && isfinite(var)) {
		*out_b = cov / var;
		*out_a = mean_y - *out_b * mean_p;
	} else {
		/* A constant program: the best fit is the mean of the targets. */
		*out_b = 0.0;
		*out_a = mean_y;
	}

	if (!isfinite(*out_a) || !isfinite(*out_b)) {
		*out_a = 0.0;
		*out_b = 1.0;
	}
}

static void
evaluate(Engine *e, GpIndividual *ind)
{
	const GpDataset *d = e->train;
	double total = 0.0;
	double a = 0.0;
	double b = 1.0;
	int i;

	if (ind->evaluated)
		return;

	for (i = 0; i < d->n_rows; i++)
		e->pred[i] = gp_tree_eval(ind->root, gp_dataset_row(d, i));

	if (e->cfg->linear_scaling)
		fit_linear_scaling(e->pred, d->y, d->n_rows, &a, &b);

	for (i = 0; i < d->n_rows; i++) {
		double residual = clamp_residual(a + b * e->pred[i] - d->y[i]);

		total += (e->cfg->metric == GP_METRIC_MAE) ? fabs(residual)
		                                           : residual * residual;
	}

	ind->raw_error = finish_metric(total, d->n_rows, e->cfg->metric);
	ind->scale_a = a;
	ind->scale_b = b;
	ind->size = gp_tree_size(ind->root);
	ind->depth = gp_tree_depth(ind->root);
	ind->fitness = ind->raw_error + e->cfg->parsimony * (double)ind->size;
	ind->evaluated = 1;
}

static int
compare_individuals(const void *lhs, const void *rhs)
{
	const GpIndividual *a = *(const GpIndividual *const *)lhs;
	const GpIndividual *b = *(const GpIndividual *const *)rhs;

	if (a->fitness < b->fitness)
		return -1;
	if (a->fitness > b->fitness)
		return 1;
	/* Equal error: prefer the smaller program. */
	return a->size - b->size;
}

static int
tournament(Engine *e)
{
	int best = (int)gp_rng_below(&e->rng, (uint32_t)e->cfg->pop_size);
	int i;

	for (i = 1; i < e->cfg->tournament_size; i++) {
		int challenger = (int)gp_rng_below(&e->rng, (uint32_t)e->cfg->pop_size);
		const GpIndividual *a = &e->pop[challenger];
		const GpIndividual *b = &e->pop[best];

		if (a->fitness < b->fitness ||
		    (a->fitness == b->fitness && a->size < b->size))
			best = challenger;
	}
	return best;
}

static GpNode *
random_tree(Engine *e)
{
	return gp_tree_ramped(&e->factory, &e->rng,
	                      e->cfg->init_min_depth, e->cfg->init_max_depth);
}

static GpNode *
op_crossover(Engine *e, GpNode *parent_a, GpNode *parent_b)
{
	int attempt;

	for (attempt = 0; attempt < GP_OPERATOR_ATTEMPTS; attempt++) {
		GpNode *child = gp_tree_clone(parent_a);
		GpNode *donor = parent_b;
		GpNode **slot = gp_tree_random_slot(&child, &e->rng, e->cfg->internal_bias);
		GpNode **donor_slot = gp_tree_random_slot(&donor, &e->rng, e->cfg->internal_bias);

		gp_tree_free(*slot);
		*slot = gp_tree_clone(*donor_slot);

		if (gp_tree_depth(child) <= e->cfg->max_depth)
			return child;
		gp_tree_free(child);
	}

	/* Every attempt overflowed the depth limit; pass the parent through. */
	return gp_tree_clone(parent_a);
}

static GpNode *
op_subtree_mutation(Engine *e, GpNode *parent)
{
	int attempt;

	for (attempt = 0; attempt < GP_OPERATOR_ATTEMPTS; attempt++) {
		GpNode *child = gp_tree_clone(parent);
		GpNode **slot = gp_tree_random_slot(&child, &e->rng, e->cfg->internal_bias);
		int budget = 1 + (int)gp_rng_below(&e->rng, (uint32_t)e->cfg->init_max_depth);

		gp_tree_free(*slot);
		*slot = gp_tree_grow(&e->factory, &e->rng, budget);

		if (gp_tree_depth(child) <= e->cfg->max_depth)
			return child;
		gp_tree_free(child);
	}

	return gp_tree_clone(parent);
}

static GpNode *
op_point_mutation(Engine *e, GpNode *parent)
{
	GpNode *child = gp_tree_clone(parent);
	int count = gp_tree_size(child);
	int pick = (int)gp_rng_below(&e->rng, (uint32_t)count);
	GpNode **slot = gp_tree_slot(&child, pick, GP_SELECT_ANY);
	GpNode *node;

	if (slot == NULL)
		return child;
	node = *slot;

	if (node->kind == GP_NODE_FUNC) {
		GpFunctionId candidates[GP_FN_COUNT];
		int arity = gp_node_arity(node);
		int n = 0;
		int i;

		/* Swap in a different primitive of the same arity, keeping the
		 * children, so the change is small and the shape is preserved. */
		for (i = 0; i < e->cfg->fset.count; i++) {
			GpFunctionId id = e->cfg->fset.ids[i];

			if (id != (GpFunctionId)node->index &&
			    gp_function(id)->arity == arity)
				candidates[n++] = id;
		}
		if (n > 0)
			node->index = (int)candidates[gp_rng_below(&e->rng, (uint32_t)n)];
	} else {
		gp_tree_free(*slot);
		*slot = gp_tree_random_terminal(&e->factory, &e->rng);
	}

	return child;
}

static int
count_constants(const GpNode *node)
{
	int total;
	int arity;
	int i;

	if (node == NULL)
		return 0;

	total = node->kind == GP_NODE_CONST ? 1 : 0;
	arity = gp_node_arity(node);
	for (i = 0; i < arity; i++)
		total += count_constants(node->child[i]);
	return total;
}

static GpNode *
nth_constant(GpNode *node, int *remaining)
{
	int arity;
	int i;

	if (node == NULL)
		return NULL;

	if (node->kind == GP_NODE_CONST) {
		if (*remaining == 0)
			return node;
		(*remaining)--;
	}

	arity = gp_node_arity(node);
	for (i = 0; i < arity; i++) {
		GpNode *found = nth_constant(node->child[i], remaining);

		if (found != NULL)
			return found;
	}
	return NULL;
}

/*
 * Numeric mutation in the spirit of Evett and Fernandez: nudge one embedded
 * constant by a Gaussian step.  When --const-temperature is set the step
 * size follows the current best error, so the search anneals from coarse to
 * fine adjustments as it converges.
 */
static GpNode *
op_const_mutation(Engine *e, GpNode *parent, double best_error)
{
	GpNode *child = gp_tree_clone(parent);
	int count = count_constants(child);
	int remaining;
	GpNode *target;
	double sigma;

	if (count == 0) {
		gp_tree_free(child);
		return op_subtree_mutation(e, parent);
	}

	remaining = (int)gp_rng_below(&e->rng, (uint32_t)count);
	target = nth_constant(child, &remaining);
	if (target == NULL)
		return child;

	sigma = e->cfg->const_mutation_sigma;
	if (e->cfg->const_temperature > 0.0 && isfinite(best_error))
		sigma = e->cfg->const_temperature * best_error;
	if (!(sigma > 1e-9))
		sigma = 1e-9;

	target->value += gp_rng_gaussian(&e->rng, 0.0, sigma);
	if (!isfinite(target->value))
		target->value = 0.0;
	if (e->cfg->integer_constants)
		target->value = (double)(long)(target->value < 0.0 ? target->value - 0.5
		                                                   : target->value + 0.5);
	return child;
}

static void
individual_reset(GpIndividual *ind, GpNode *root)
{
	ind->root = root;
	ind->raw_error = GP_HUGE_ERROR;
	ind->fitness = GP_HUGE_ERROR;
	ind->scale_a = 0.0;
	ind->scale_b = 1.0;
	ind->size = 0;
	ind->depth = 0;
	ind->evaluated = 0;
}

static void
individual_adopt(GpIndividual *dst, const GpIndividual *src, GpNode *clone)
{
	dst->root = clone;
	dst->raw_error = src->raw_error;
	dst->fitness = src->fitness;
	dst->scale_a = src->scale_a;
	dst->scale_b = src->scale_b;
	dst->size = src->size;
	dst->depth = src->depth;
	dst->evaluated = src->evaluated;
}

static int
engine_init(Engine *e, const GpConfig *cfg, const GpDataset *train, uint64_t seed)
{
	int i;

	memset(e, 0, sizeof(*e));
	e->cfg = cfg;
	e->train = train;
	gp_rng_seed(&e->rng, seed);

	e->factory.fset = &cfg->fset;
	e->factory.n_vars = train->n_vars;
	e->factory.const_min = cfg->const_min;
	e->factory.const_max = cfg->const_max;
	e->factory.const_prob = cfg->const_prob;
	e->factory.integer_constants = cfg->integer_constants;

	e->pop = calloc((size_t)cfg->pop_size, sizeof(*e->pop));
	e->next = calloc((size_t)cfg->pop_size, sizeof(*e->next));
	e->sorted = calloc((size_t)cfg->pop_size, sizeof(*e->sorted));
	e->pred = calloc((size_t)train->n_rows, sizeof(*e->pred));
	if (e->pop == NULL || e->next == NULL || e->sorted == NULL || e->pred == NULL)
		return -1;

	for (i = 0; i < cfg->pop_size; i++)
		individual_reset(&e->pop[i], random_tree(e));
	return 0;
}

static void
engine_free(Engine *e)
{
	int i;

	if (e->pop != NULL) {
		for (i = 0; i < e->cfg->pop_size; i++)
			gp_tree_free(e->pop[i].root);
		free(e->pop);
	}
	free(e->next);
	free(e->sorted);
	free(e->pred);
	memset(e, 0, sizeof(*e));
}

static void
breed(Engine *e, double best_error)
{
	const GpConfig *cfg = e->cfg;
	int filled = 0;
	int i;

	for (i = 0; i < cfg->elitism; i++) {
		individual_adopt(&e->next[filled], e->sorted[i],
		                 gp_tree_clone(e->sorted[i]->root));
		filled++;
	}

	while (filled < cfg->pop_size) {
		double roll = gp_rng_double(&e->rng);
		double threshold = cfg->crossover_rate;
		GpIndividual *parent = &e->pop[tournament(e)];
		GpNode *child;

		if (roll < threshold) {
			GpIndividual *mate = &e->pop[tournament(e)];

			child = op_crossover(e, parent->root, mate->root);
		} else if (roll < (threshold += cfg->subtree_mutation_rate)) {
			child = op_subtree_mutation(e, parent->root);
		} else if (roll < (threshold += cfg->point_mutation_rate)) {
			child = op_point_mutation(e, parent->root);
		} else if (roll < (threshold += cfg->const_mutation_rate)) {
			child = op_const_mutation(e, parent->root, best_error);
		} else {
			/* Reproduction: an exact copy keeps its cached fitness. */
			individual_adopt(&e->next[filled], parent, gp_tree_clone(parent->root));
			filled++;
			continue;
		}

		individual_reset(&e->next[filled], child);
		filled++;
	}

	for (i = 0; i < cfg->pop_size; i++)
		gp_tree_free(e->pop[i].root);
	memcpy(e->pop, e->next, (size_t)cfg->pop_size * sizeof(*e->pop));
}

/*
 * A partial restart: keep the elites, throw away the rest of a population
 * that has stopped improving and refill with fresh random programs.  The
 * original code re-seeded the entire population, discarding the best
 * solution found so far.
 */
static void
partial_restart(Engine *e)
{
	const GpConfig *cfg = e->cfg;
	int keep = cfg->elitism > 0 ? cfg->elitism : 1;
	int replace = (int)((double)cfg->pop_size * cfg->restart_fraction);
	int i;

	if (replace > cfg->pop_size - keep)
		replace = cfg->pop_size - keep;

	for (i = 0; i < replace; i++) {
		GpIndividual *victim = e->sorted[cfg->pop_size - 1 - i];

		gp_tree_free(victim->root);
		individual_reset(victim, random_tree(e));
	}
}

int
gp_run(const GpConfig *cfg, const GpDataset *train, const GpDataset *test,
       uint64_t seed, GpRunResult *result, FILE *log)
{
	Engine e;
	double best_so_far = INFINITY;
	int stagnant = 0;
	int gen;

	gp_run_result_init(result);

	if (engine_init(&e, cfg, train, seed) != 0) {
		engine_free(&e);
		return -1;
	}

	result->history = calloc((size_t)cfg->generations, sizeof(*result->history));
	if (result->history == NULL) {
		engine_free(&e);
		return -1;
	}

	for (gen = 0; gen < cfg->generations; gen++) {
		GpIndividual *best;
		double error_sum = 0.0;
		double size_sum = 0.0;
		int i;

		for (i = 0; i < cfg->pop_size; i++) {
			evaluate(&e, &e.pop[i]);
			e.sorted[i] = &e.pop[i];
			error_sum += e.pop[i].raw_error;
			size_sum += e.pop[i].size;
		}
		qsort(e.sorted, (size_t)cfg->pop_size, sizeof(*e.sorted), compare_individuals);
		best = e.sorted[0];

		result->history[gen] = best->raw_error;
		result->history_len = gen + 1;
		result->generations_used = gen + 1;

		if (log != NULL && cfg->report_every > 0 &&
		    (gen % cfg->report_every == 0 || gen == cfg->generations - 1)) {
			fprintf(log,
			        "  gen %4d  best %-12.6g  mean %-12.6g  size %3d  depth %2d  avg size %.1f\n",
			        gen, best->raw_error, error_sum / cfg->pop_size,
			        best->size, best->depth, size_sum / cfg->pop_size);
			fflush(log);
		}

		if (best->raw_error <= cfg->target_error) {
			result->solved = 1;
			break;
		}

		if (best->raw_error < best_so_far - 1e-12) {
			best_so_far = best->raw_error;
			stagnant = 0;
		} else {
			stagnant++;
		}

		if (cfg->stagnation_limit > 0 && stagnant >= cfg->stagnation_limit &&
		    gen < cfg->generations - 1) {
			partial_restart(&e);
			result->restarts++;
			stagnant = 0;
			if (log != NULL && cfg->report_every > 0)
				fprintf(log, "  gen %4d  stalled; restarting %.0f%% of the population\n",
				        gen, cfg->restart_fraction * 100.0);
			continue;
		}

		if (gen < cfg->generations - 1)
			breed(&e, best->raw_error);
	}

	{
		GpIndividual *best = e.sorted[0];

		result->best = gp_tree_clone(best->root);
		result->scale_a = best->scale_a;
		result->scale_b = best->scale_b;
		result->train_error = best->raw_error;
		result->size = best->size;
		result->depth = best->depth;

		if (test != NULL && test->n_rows > 0)
			result->test_error = gp_evaluate_error(result->best, test, cfg->metric,
			                                       result->scale_a, result->scale_b);
	}

	engine_free(&e);
	return 0;
}
