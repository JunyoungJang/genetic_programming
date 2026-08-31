/*
 * Deterministic pseudo random number generator (PCG-XSH-RR 64/32).
 *
 * The legacy implementation used rand()/srand(), whose sequence differs
 * between C libraries, so experiments could not be reproduced across
 * machines.  This generator produces the same stream everywhere for a
 * given seed.
 */
#ifndef GP_RNG_H
#define GP_RNG_H

#include <stdint.h>

typedef struct {
	uint64_t state;
	uint64_t inc;
} GpRng;

void gp_rng_seed(GpRng *rng, uint64_t seed);

uint32_t gp_rng_u32(GpRng *rng);

/* Uniform integer in [0, bound), rejection sampled so it stays unbiased. */
uint32_t gp_rng_below(GpRng *rng, uint32_t bound);

/* Uniform double in [0, 1). */
double gp_rng_double(GpRng *rng);

/* Uniform double in [lo, hi). */
double gp_rng_range(GpRng *rng, double lo, double hi);

double gp_rng_gaussian(GpRng *rng, double mean, double stddev);

int gp_rng_bool(GpRng *rng);

/* Seed material derived from the clock, for `--seed random`. */
uint64_t gp_rng_entropy(void);

#endif /* GP_RNG_H */
