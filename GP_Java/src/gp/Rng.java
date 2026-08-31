package gp;

/**
 * Deterministic pseudo random number generator (PCG-XSH-RR 64/32).
 *
 * <p>The same generator backs the C implementation, so a given seed produces
 * the same stream in both. {@code java.util.Random} would have been easier,
 * but its sequence is a JDK implementation detail and it draws differently
 * from the C side, which makes cross-checking the two engines impossible.
 */
public final class Rng {

    private static final double TWO_POW_53 = 9007199254740992.0;

    private long state;
    private final long inc;

    public Rng(long seed) {
        this.state = 0L;
        this.inc = (seed << 1) | 1L;
        nextInt();
        this.state += 0x853c49e6748fea9bL ^ seed;
        nextInt();
    }

    /** Returns the next 32 random bits, as an unsigned value widened to int. */
    public int nextInt() {
        long old = state;
        state = old * 6364136223846793005L + inc;
        int xorshifted = (int) (((old >>> 18) ^ old) >>> 27);
        int rot = (int) (old >>> 59);
        return Integer.rotateRight(xorshifted, rot);
    }

    /** Uniform value in {@code [0, bound)}, rejection sampled to stay unbiased. */
    public int nextInt(int bound) {
        if (bound < 2) {
            return 0;
        }
        long unsignedBound = bound & 0xffffffffL;
        long threshold = Long.remainderUnsigned(-unsignedBound, unsignedBound);
        while (true) {
            long r = nextInt() & 0xffffffffL;
            if (r >= threshold) {
                return (int) Long.remainderUnsigned(r, unsignedBound);
            }
        }
    }

    /** Uniform value in {@code [0, 1)} with the full 53 bits of a double. */
    public double nextDouble() {
        long hi = (nextInt() & 0xffffffffL) >>> 5;
        long lo = (nextInt() & 0xffffffffL) >>> 6;
        return ((hi << 26) | lo) / TWO_POW_53;
    }

    /** Uniform value in {@code [lo, hi)}. */
    public double nextDouble(double lo, double hi) {
        return lo + nextDouble() * (hi - lo);
    }

    public boolean nextBoolean() {
        return (nextInt() & 1) != 0;
    }

    public double nextGaussian(double mean, double stddev) {
        double u1;
        do {
            u1 = nextDouble();
        } while (u1 <= 1e-12);
        double u2 = nextDouble();
        return mean + stddev * Math.sqrt(-2.0 * Math.log(u1)) * Math.cos(2.0 * Math.PI * u2);
    }
}
