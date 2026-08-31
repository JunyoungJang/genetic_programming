#include "gp_rng.h"

#include <math.h>
#include <time.h>

void
gp_rng_seed(GpRng *rng, uint64_t seed)
{
	rng->state = 0u;
	rng->inc = (seed << 1u) | 1u;
	(void)gp_rng_u32(rng);
	rng->state += 0x853c49e6748fea9bULL ^ seed;
	(void)gp_rng_u32(rng);
}

uint32_t
gp_rng_u32(GpRng *rng)
{
	uint64_t old = rng->state;
	uint32_t xorshifted;
	uint32_t rot;

	rng->state = old * 6364136223846793005ULL + rng->inc;
	xorshifted = (uint32_t)(((old >> 18u) ^ old) >> 27u);
	rot = (uint32_t)(old >> 59u);
	return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
}

uint32_t
gp_rng_below(GpRng *rng, uint32_t bound)
{
	uint32_t threshold;
	uint32_t r;

	if (bound < 2u)
		return 0u;

	/* Discard the values that would make the modulo biased. */
	threshold = (uint32_t)(-(int32_t)bound) % bound;
	for (;;) {
		r = gp_rng_u32(rng);
		if (r >= threshold)
			return r % bound;
	}
}

double
gp_rng_double(GpRng *rng)
{
	/* 53 significant bits, the full precision of a double. */
	uint64_t hi = (uint64_t)(gp_rng_u32(rng) >> 5);
	uint64_t lo = (uint64_t)(gp_rng_u32(rng) >> 6);

	return (double)((hi << 26) | lo) * (1.0 / 9007199254740992.0);
}

double
gp_rng_range(GpRng *rng, double lo, double hi)
{
	return lo + gp_rng_double(rng) * (hi - lo);
}

double
gp_rng_gaussian(GpRng *rng, double mean, double stddev)
{
	double u1;
	double u2;

	do {
		u1 = gp_rng_double(rng);
	} while (u1 <= 1e-12);
	u2 = gp_rng_double(rng);

	return mean + stddev * sqrt(-2.0 * log(u1)) * cos(2.0 * 3.14159265358979323846 * u2);
}

int
gp_rng_bool(GpRng *rng)
{
	return (int)(gp_rng_u32(rng) & 1u);
}

uint64_t
gp_rng_entropy(void)
{
	uint64_t t = (uint64_t)time(NULL);
	uint64_t c = (uint64_t)clock();
	uint64_t mixed = t * 0x9e3779b97f4a7c15ULL + c;

	mixed ^= mixed >> 30;
	mixed *= 0xbf58476d1ce4e5b9ULL;
	mixed ^= mixed >> 27;
	mixed *= 0x94d049bb133111ebULL;
	mixed ^= mixed >> 31;
	return mixed;
}
