package gp;

import java.io.IOException;
import java.io.PrintStream;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;

/**
 * The evolutionary loop.
 *
 * <p>One call to {@link #run} performs a single independent run: initialise a
 * population, then repeatedly evaluate, select and breed until the target error
 * is reached or the generation budget runs out.
 */
public final class GPEvolve {

    /** Error assigned to a program whose output cannot be scored. */
    private static final double HUGE_ERROR = 1e12;

    /** Residuals are clamped before squaring so the metric cannot overflow. */
    private static final double RESIDUAL_CLAMP = 1e6;

    /** An evaluated program. */
    public record Individual(Node root, double rawError, double fitness,
                             double scaleA, double scaleB, int size, int depth) {
    }

    /** The outcome of one run. */
    public record Result(boolean solved, int generationsUsed, int restarts, Node best,
                         double scaleA, double scaleB, double trainError, double testError,
                         int size, int depth, double[] history) {
    }

    private static final Comparator<Individual> BY_QUALITY =
            Comparator.comparingDouble(Individual::fitness).thenComparingInt(Individual::size);

    private final GPSettings settings;
    private final Dataset train;
    private final Dataset test;
    private final Rng rng;
    private final GPTree factory;
    private final double[] predictions;

    public GPEvolve(GPSettings settings, Dataset train, Dataset test, long seed) {
        this.settings = settings;
        this.train = train;
        this.test = test;
        this.rng = new Rng(seed);
        this.factory = new GPTree(settings, train.variableCount(), rng);
        this.predictions = new double[train.rowCount()];
    }

    public Result run(PrintStream log) {
        List<Individual> population = new ArrayList<>(settings.populationSize);
        for (int i = 0; i < settings.populationSize; i++) {
            population.add(evaluate(factory.ramped()));
        }

        double[] history = new double[settings.generations];
        double bestSoFar = Double.POSITIVE_INFINITY;
        int stagnant = 0;
        int restarts = 0;
        int generation = 0;
        boolean solved = false;
        Individual best = population.get(0);

        for (; generation < settings.generations; generation++) {
            population.sort(BY_QUALITY);
            best = population.get(0);
            history[generation] = best.rawError();

            if (log != null && settings.reportEvery > 0
                    && (generation % settings.reportEvery == 0
                        || generation == settings.generations - 1)) {
                log.printf("  gen %4d  best %-12s  mean %-12s  size %3d  depth %2d  avg size %.1f%n",
                        generation, Format.g(best.rawError()), Format.g(meanError(population)),
                        best.size(), best.depth(), meanSize(population));
            }

            if (best.rawError() <= settings.targetError) {
                solved = true;
                break;
            }

            if (best.rawError() < bestSoFar - 1e-12) {
                bestSoFar = best.rawError();
                stagnant = 0;
            } else {
                stagnant++;
            }

            if (settings.stagnationLimit > 0 && stagnant >= settings.stagnationLimit
                    && generation < settings.generations - 1) {
                partialRestart(population);
                restarts++;
                stagnant = 0;
                if (log != null && settings.reportEvery > 0) {
                    log.printf("  gen %4d  stalled; restarting %.0f%% of the population%n",
                            generation, settings.restartFraction * 100.0);
                }
                continue;
            }

            if (generation < settings.generations - 1) {
                population = breed(population, best.rawError());
            }
        }

        int generationsUsed = Math.min(generation + 1, settings.generations);
        double testError = test != null && test.rowCount() > 0
                ? error(best.root(), test, settings.metric, best.scaleA(), best.scaleB())
                : Double.NaN;

        return new Result(solved, generationsUsed, restarts, best.root(),
                best.scaleA(), best.scaleB(), best.rawError(), testError,
                best.size(), best.depth(), Arrays.copyOf(history, generationsUsed));
    }

    private List<Individual> breed(List<Individual> population, double bestError) {
        List<Individual> next = new ArrayList<>(settings.populationSize);

        // Elites carry their evaluation across unchanged, so they cost nothing.
        for (int i = 0; i < settings.elitism; i++) {
            next.add(population.get(i));
        }

        double sigma = settings.constantTemperature > 0.0 && Double.isFinite(bestError)
                ? settings.constantTemperature * bestError
                : settings.constantSigma;

        while (next.size() < settings.populationSize) {
            double roll = rng.nextDouble();
            Individual parent = tournament(population);
            double threshold = settings.crossoverRate;

            if (roll < threshold) {
                next.add(evaluate(factory.crossover(parent.root(), tournament(population).root())));
            } else if (roll < (threshold += settings.subtreeMutationRate)) {
                next.add(evaluate(factory.subtreeMutation(parent.root())));
            } else if (roll < (threshold += settings.pointMutationRate)) {
                next.add(evaluate(factory.pointMutation(parent.root())));
            } else if (roll < threshold + settings.constantMutationRate) {
                next.add(evaluate(factory.constantMutation(parent.root(), sigma)));
            } else {
                next.add(parent);
            }
        }
        return next;
    }

    /**
     * Keeps the elites, throws away the rest of a population that has stopped
     * improving and refills with fresh random programs. The original code
     * re-seeded everything, discarding the best solution found so far.
     */
    private void partialRestart(List<Individual> population) {
        int keep = Math.max(settings.elitism, 1);
        int replace = Math.min((int) (settings.populationSize * settings.restartFraction),
                settings.populationSize - keep);
        for (int i = 0; i < replace; i++) {
            population.set(settings.populationSize - 1 - i, evaluate(factory.ramped()));
        }
    }

    private Individual tournament(List<Individual> population) {
        Individual best = population.get(rng.nextInt(population.size()));
        for (int i = 1; i < settings.tournamentSize; i++) {
            Individual challenger = population.get(rng.nextInt(population.size()));
            if (BY_QUALITY.compare(challenger, best) < 0) {
                best = challenger;
            }
        }
        return best;
    }

    private Individual evaluate(Node root) {
        for (int i = 0; i < train.rowCount(); i++) {
            predictions[i] = Trees.eval(root, train.inputRow(i));
        }

        double a = 0.0;
        double b = 1.0;
        if (settings.linearScaling) {
            double[] scaling = fitLinearScaling(predictions, train);
            a = scaling[0];
            b = scaling[1];
        }

        double total = 0.0;
        for (int i = 0; i < train.rowCount(); i++) {
            double residual = clampResidual(a + b * predictions[i] - train.target(i));
            total += settings.metric == GPSettings.Metric.MAE
                    ? Math.abs(residual)
                    : residual * residual;
        }

        double rawError = finishMetric(total, train.rowCount(), settings.metric);
        int size = Trees.size(root);
        return new Individual(root, rawError, rawError + settings.parsimony * size,
                a, b, size, Trees.depth(root));
    }

    /**
     * Keijzer's linear scaling: before scoring, fit the best a and b for
     * y ~ a + b * program. A program with the right shape but the wrong
     * amplitude then scores well instead of being discarded.
     */
    private static double[] fitLinearScaling(double[] predictions, Dataset data) {
        int n = data.rowCount();
        double meanP = 0.0;
        double meanY = 0.0;
        for (int i = 0; i < n; i++) {
            meanP += predictions[i];
            meanY += data.target(i);
        }
        meanP /= n;
        meanY /= n;

        double covariance = 0.0;
        double variance = 0.0;
        for (int i = 0; i < n; i++) {
            double dp = predictions[i] - meanP;
            covariance += dp * (data.target(i) - meanY);
            variance += dp * dp;
        }

        double b = 0.0;
        double a = meanY;
        if (variance > 1e-12 && Double.isFinite(covariance)) {
            b = covariance / variance;
            a = meanY - b * meanP;
        }
        if (!Double.isFinite(a) || !Double.isFinite(b)) {
            return new double[] {0.0, 1.0};
        }
        return new double[] {a, b};
    }

    /** Error of {@code root} on {@code data} under the given linear scaling. */
    public static double error(Node root, Dataset data, GPSettings.Metric metric,
                               double scaleA, double scaleB) {
        if (data == null || data.rowCount() == 0) {
            return Double.NaN;
        }
        double total = 0.0;
        for (int i = 0; i < data.rowCount(); i++) {
            double residual = clampResidual(
                    scaleA + scaleB * Trees.eval(root, data.inputRow(i)) - data.target(i));
            total += metric == GPSettings.Metric.MAE ? Math.abs(residual) : residual * residual;
        }
        return finishMetric(total, data.rowCount(), metric);
    }

    private static double clampResidual(double value) {
        if (!Double.isFinite(value)) {
            return RESIDUAL_CLAMP;
        }
        return Math.max(-RESIDUAL_CLAMP, Math.min(RESIDUAL_CLAMP, value));
    }

    private static double finishMetric(double total, int rows, GPSettings.Metric metric) {
        double value = total / rows;
        if (metric == GPSettings.Metric.RMSE) {
            value = Math.sqrt(value);
        }
        return Double.isFinite(value) ? value : HUGE_ERROR;
    }

    private static double meanError(List<Individual> population) {
        double total = 0.0;
        for (Individual individual : population) {
            total += individual.rawError();
        }
        return total / population.size();
    }

    private static double meanSize(List<Individual> population) {
        double total = 0.0;
        for (Individual individual : population) {
            total += individual.size();
        }
        return total / population.size();
    }

    /* ------------------------------------------------------------------ */

    public static void main(String[] args) {
        GPSettings settings;
        try {
            settings = GPSettings.parse(args);
            if (settings == null) {
                GPSettings.printUsage(System.out);
                return;
            }
            settings.validate();
        } catch (IllegalArgumentException e) {
            System.err.println("gp: " + e.getMessage());
            System.exit(1);
            return;
        }

        Dataset full;
        try {
            full = Dataset.load(Path.of(settings.datasetPath));
        } catch (IOException e) {
            System.err.println("gp: " + e.getMessage());
            System.exit(1);
            return;
        }

        Dataset[] halves = full.split(settings.trainFraction, new Rng(settings.seed ^ 0x5bf03635L));
        Dataset train = halves[0];
        Dataset test = halves[1];

        if (!settings.quiet) {
            printHeader(settings, full, train, test);
        }

        int solvedCount = 0;
        double bestOverall = Double.POSITIVE_INFINITY;
        int[] generationCounts = new int[settings.runs];

        for (int run = 0; run < settings.runs; run++) {
            if (!settings.quiet && settings.runs > 1) {
                System.out.printf("run %d/%d (seed %d)%n", run + 1, settings.runs,
                        settings.seed + run);
            }

            PrintStream log = settings.quiet ? null : System.out;
            Result result = new GPEvolve(settings, train, test, settings.seed + run).run(log);

            generationCounts[run] = result.generationsUsed();
            if (result.solved()) {
                solvedCount++;
            }
            bestOverall = Math.min(bestOverall, result.trainError());

            if (!settings.quiet) {
                System.out.printf("  %s after %d generation%s (%d restart%s)%n",
                        result.solved() ? "solved" : "stopped",
                        result.generationsUsed(), result.generationsUsed() == 1 ? "" : "s",
                        result.restarts(), result.restarts() == 1 ? "" : "s");
            }
            printSolution(settings, train, result);

            if (settings.showHistory) {
                System.out.printf("  history: generation,best_%s%n", settings.metric.lowerCase());
                for (int g = 0; g < result.history().length; g++) {
                    System.out.printf("  %d,%.10g%n", g, result.history()[g]);
                }
            }
            if (!settings.quiet) {
                System.out.println();
            }
        }

        if (settings.runs > 1) {
            Arrays.sort(generationCounts);
            System.out.printf("summary: solved %d/%d runs, best %s %s, median generations %d%n",
                    solvedCount, settings.runs, settings.metric.lowerCase(),
                    Format.g(bestOverall), generationCounts[generationCounts.length / 2]);
        }

        System.exit(solvedCount > 0 ? 0 : 2);
    }

    private static void printHeader(GPSettings settings, Dataset full, Dataset train, Dataset test) {
        System.out.printf("dataset    : %s (%d row%s, %d variable%s)%n",
                settings.datasetPath, full.rowCount(), full.rowCount() == 1 ? "" : "s",
                full.variableCount(), full.variableCount() == 1 ? "" : "s");
        if (test.rowCount() > 0) {
            System.out.printf("split      : %d training / %d held out%n",
                    train.rowCount(), test.rowCount());
        }
        System.out.printf("primitives : %s%n", Primitive.describe(settings.functions));
        System.out.printf("fitness    : %s, target %s%s%s%n",
                settings.metric.lowerCase(), Format.g(settings.targetError),
                settings.linearScaling ? ", linear scaling" : "",
                settings.parsimony > 0.0 ? ", parsimony pressure" : "");
        System.out.printf("population : %d individuals, %d generations, tournament %d, elitism %d%n",
                settings.populationSize, settings.generations, settings.tournamentSize,
                settings.elitism);
        System.out.printf("depth      : init %d-%d, ceiling %d%n",
                settings.initMinDepth, settings.initMaxDepth, settings.maxDepth);
        System.out.printf("seed       : %d%s%n%n",
                settings.seed, settings.seedIsRandom ? " (random)" : "");
    }

    private static void printSolution(GPSettings settings, Dataset train, Result result) {
        Node simplified = Trees.simplify(result.best());
        String expression = Trees.format(simplified, train.variableNames());
        System.out.printf("  %s(%s) = ", train.targetName(),
                String.join(", ", train.variableNames()));
        if (settings.linearScaling && (result.scaleA() != 0.0 || result.scaleB() != 1.0)) {
            System.out.printf("%s + %s * (%s)%n",
                    Format.g(result.scaleA()), Format.g(result.scaleB()), expression);
        } else {
            System.out.println(expression);
        }

        System.out.printf("  train %s %s", settings.metric.lowerCase(),
                Format.g(result.trainError()));
        if (!Double.isNaN(result.testError())) {
            System.out.printf("   test %s %s", settings.metric.lowerCase(),
                    Format.g(result.testError()));
        }
        System.out.printf("   size %d   depth %d", result.size(), result.depth());
        int simplifiedSize = Trees.size(simplified);
        if (simplifiedSize < result.size()) {
            System.out.printf("   (%d nodes once simplified)", simplifiedSize);
        }
        System.out.println();
    }
}
