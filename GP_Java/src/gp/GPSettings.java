package gp;

import java.io.PrintStream;
import java.util.List;
import java.util.Locale;

/**
 * Every knob of a run, and the command line parser that fills it in.
 *
 * <p>This is a plain mutable data holder: the original class held the same
 * information as {@code static final} constants, so changing the population
 * size or the training data meant editing and recompiling the source.
 */
public final class GPSettings {

    public enum Metric {
        MAE, MSE, RMSE;

        public String lowerCase() {
            return name().toLowerCase(Locale.ROOT);
        }
    }

    public String datasetPath;

    public int populationSize = 1000;
    public int generations = 200;
    public int runs = 1;
    public int tournamentSize = 7;
    public int elitism = 2;

    public int maxDepth = 8;
    public int initMinDepth = 2;
    public int initMaxDepth = 6;

    public double crossoverRate = 0.70;
    public double subtreeMutationRate = 0.15;
    public double pointMutationRate = 0.05;
    public double constantMutationRate = 0.05;

    public double constantSigma = 0.5;
    /**
     * When positive, the constant perturbation step becomes
     * {@code constantTemperature * bestError} instead of {@link #constantSigma},
     * so numeric tuning anneals as the run converges.
     */
    public double constantTemperature = 1.0;
    public double internalBias = 0.9;

    public double constantMin = -5.0;
    public double constantMax = 5.0;
    public double constantProbability = 0.4;
    public boolean integerConstants;

    public Metric metric = Metric.RMSE;
    public double targetError = 1e-4;
    public double parsimony;
    public boolean linearScaling;

    public int stagnationLimit = 30;
    public double restartFraction = 0.5;

    public double trainFraction = 1.0;

    public long seed = 20130101L;
    public boolean seedIsRandom;

    public int reportEvery = 10;
    public boolean quiet;
    public boolean showHistory;

    public List<Primitive> functions = Primitive.defaultSet();

    /** Returns null when the caller asked for {@code --help}. */
    public static GPSettings parse(String[] args) {
        GPSettings settings = new GPSettings();

        for (int i = 0; i < args.length; i++) {
            String arg = args[i];
            switch (arg) {
                case "-h", "--help" -> {
                    return null;
                }
                case "--pop-size" -> settings.populationSize = intValue(args, ++i, arg);
                case "--generations" -> settings.generations = intValue(args, ++i, arg);
                case "--runs" -> settings.runs = intValue(args, ++i, arg);
                case "--tournament" -> settings.tournamentSize = intValue(args, ++i, arg);
                case "--elitism" -> settings.elitism = intValue(args, ++i, arg);
                case "--max-depth" -> settings.maxDepth = intValue(args, ++i, arg);
                case "--init-min-depth" -> settings.initMinDepth = intValue(args, ++i, arg);
                case "--init-max-depth" -> settings.initMaxDepth = intValue(args, ++i, arg);
                case "--stagnation" -> settings.stagnationLimit = intValue(args, ++i, arg);
                case "--report-every" -> settings.reportEvery = intValue(args, ++i, arg);
                case "--crossover" -> settings.crossoverRate = doubleValue(args, ++i, arg);
                case "--subtree-mutation" -> settings.subtreeMutationRate = doubleValue(args, ++i, arg);
                case "--point-mutation" -> settings.pointMutationRate = doubleValue(args, ++i, arg);
                case "--const-mutation" -> settings.constantMutationRate = doubleValue(args, ++i, arg);
                case "--const-sigma" -> settings.constantSigma = doubleValue(args, ++i, arg);
                case "--const-temperature" -> settings.constantTemperature = doubleValue(args, ++i, arg);
                case "--internal-bias" -> settings.internalBias = doubleValue(args, ++i, arg);
                case "--const-min" -> settings.constantMin = doubleValue(args, ++i, arg);
                case "--const-max" -> settings.constantMax = doubleValue(args, ++i, arg);
                case "--const-prob" -> settings.constantProbability = doubleValue(args, ++i, arg);
                case "--target" -> settings.targetError = doubleValue(args, ++i, arg);
                case "--parsimony" -> settings.parsimony = doubleValue(args, ++i, arg);
                case "--restart-fraction" -> settings.restartFraction = doubleValue(args, ++i, arg);
                case "--train-fraction" -> settings.trainFraction = doubleValue(args, ++i, arg);
                case "--integer-constants" -> settings.integerConstants = true;
                case "--linear-scaling" -> settings.linearScaling = true;
                case "--history" -> settings.showHistory = true;
                case "--quiet" -> settings.quiet = true;
                case "--metric" -> settings.metric =
                        Metric.valueOf(stringValue(args, ++i, arg).toUpperCase(Locale.ROOT));
                case "--functions" -> settings.functions =
                        Primitive.parseSet(stringValue(args, ++i, arg));
                case "--seed" -> {
                    String value = stringValue(args, ++i, arg);
                    if (value.equals("random")) {
                        settings.seedIsRandom = true;
                        settings.seed = System.nanoTime();
                    } else {
                        settings.seed = Long.parseLong(value);
                    }
                }
                default -> {
                    if (arg.startsWith("-") && arg.length() > 1) {
                        throw new IllegalArgumentException(
                                "unknown option '" + arg + "' (try --help)");
                    }
                    if (settings.datasetPath != null) {
                        throw new IllegalArgumentException("more than one dataset given ('"
                                + settings.datasetPath + "' and '" + arg + "')");
                    }
                    settings.datasetPath = arg;
                }
            }
        }
        return settings;
    }

    public void validate() {
        require(datasetPath != null, "no dataset given (try --help)");
        require(populationSize >= 2, "--pop-size must be at least 2");
        require(generations >= 1, "--generations must be at least 1");
        require(runs >= 1, "--runs must be at least 1");
        require(tournamentSize >= 1 && tournamentSize <= populationSize,
                "--tournament must be between 1 and the population size");
        require(elitism >= 0 && elitism < populationSize,
                "--elitism must be between 0 and pop-size - 1");
        require(maxDepth >= 1, "--max-depth must be at least 1");
        require(initMinDepth >= 1 && initMaxDepth >= initMinDepth,
                "--init-min-depth must be >= 1 and <= --init-max-depth");
        require(initMaxDepth <= maxDepth, "--init-max-depth cannot exceed --max-depth");
        require(constantMin <= constantMax, "--const-min cannot exceed --const-max");
        require(targetError >= 0.0, "--target cannot be negative");
        require(parsimony >= 0.0, "--parsimony cannot be negative");
        require(constantSigma >= 0.0 && constantTemperature >= 0.0,
                "--const-sigma and --const-temperature cannot be negative");
        require(trainFraction > 0.0 && trainFraction <= 1.0,
                "--train-fraction must be in (0, 1]");

        probability(crossoverRate, "--crossover");
        probability(subtreeMutationRate, "--subtree-mutation");
        probability(pointMutationRate, "--point-mutation");
        probability(constantMutationRate, "--const-mutation");
        probability(internalBias, "--internal-bias");
        probability(constantProbability, "--const-prob");
        probability(restartFraction, "--restart-fraction");

        double total = crossoverRate + subtreeMutationRate + pointMutationRate
                + constantMutationRate;
        require(total <= 1.0 + 1e-9, String.format(
                "operator rates sum to %.3f; they must total at most 1", total));
    }

    private static void require(boolean condition, String message) {
        if (!condition) {
            throw new IllegalArgumentException(message);
        }
    }

    private static void probability(double value, String name) {
        require(value >= 0.0 && value <= 1.0, name + " must be between 0 and 1");
    }

    private static String stringValue(String[] args, int index, String option) {
        if (index >= args.length) {
            throw new IllegalArgumentException(option + " requires a value");
        }
        return args[index];
    }

    private static int intValue(String[] args, int index, String option) {
        String text = stringValue(args, index, option);
        try {
            return Integer.parseInt(text);
        } catch (NumberFormatException e) {
            throw new IllegalArgumentException(option + " expects an integer, got '" + text + "'");
        }
    }

    private static double doubleValue(String[] args, int index, String option) {
        String text = stringValue(args, index, option);
        try {
            return Double.parseDouble(text);
        } catch (NumberFormatException e) {
            throw new IllegalArgumentException(option + " expects a number, got '" + text + "'");
        }
    }

    public static void printUsage(PrintStream out) {
        out.print("""
                Genetic programming for symbolic regression.

                Usage: java -jar gp.jar [options] <dataset>

                The dataset is a text file of whitespace- or comma-separated rows where the
                last column is the target and the preceding columns are input variables.

                Population and search
                  --pop-size N            individuals per generation (default 1000)
                  --generations N         maximum generations per run (default 200)
                  --runs N                independent runs; reports a success rate (default 1)
                  --tournament N          tournament size for selection (default 7)
                  --elitism N             best individuals copied verbatim (default 2)
                  --seed N|random         RNG seed; results are reproducible (default 20130101)

                Program shape
                  --max-depth N           hard depth ceiling for any individual (default 8)
                  --init-min-depth N      ramped half-and-half lower bound (default 2)
                  --init-max-depth N      ramped half-and-half upper bound (default 6)
                  --functions LIST        comma-separated primitives (default add,sub,mul,div)
                                          available: add sub mul div min max neg abs sqrt
                                                     square exp log sin cos tanh

                Genetic operators (remaining probability becomes reproduction)
                  --crossover P           subtree crossover rate (default 0.70)
                  --subtree-mutation P    subtree mutation rate (default 0.15)
                  --point-mutation P      point mutation rate (default 0.05)
                  --const-mutation P      constant perturbation rate (default 0.05)
                  --const-sigma X         stddev of the constant perturbation, used only when
                                          --const-temperature is 0 (default 0.5)
                  --const-temperature X   anneal that stddev to X * current best error, so
                                          tuning gets finer as the run converges; 0 uses the
                                          fixed --const-sigma instead (default 1)
                  --internal-bias P       chance of cutting at an internal node (default 0.9)

                Constants
                  --const-min X           lower bound for random constants (default -5)
                  --const-max X           upper bound for random constants (default 5)
                  --const-prob P          chance a terminal is a constant (default 0.4)
                  --integer-constants     restrict random constants to integers

                Fitness
                  --metric mae|mse|rmse   error measure (default rmse)
                  --target X              stop once the error reaches X (default 1e-4)
                  --parsimony X           penalty added per tree node (default 0)
                  --linear-scaling        fit y ~ a + b*program before scoring
                  --train-fraction P      hold out the rest of the rows for testing (default 1)

                Restarts and reporting
                  --stagnation N          generations without progress before a partial
                                          restart; 0 disables (default 30)
                  --restart-fraction P    share of the population replaced (default 0.5)
                  --report-every N        print progress every N generations; 0 for silent
                  --history               print the best-of-generation error series as CSV
                  --quiet                 only print the final result
                  -h, --help              show this message

                Exit status
                  0  at least one run reached the target error
                  1  the run could not start (bad options, unreadable dataset)
                  2  the search finished without reaching the target error
                """);
    }
}
