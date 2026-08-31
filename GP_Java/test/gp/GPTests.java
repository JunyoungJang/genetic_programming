package gp;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

/**
 * Unit tests for the genetic programming library.
 *
 * <p>Deliberately dependency-free so that {@code make test} needs nothing but a
 * JDK: run with {@code java gp.GPTests}.
 */
public final class GPTests {

    private static int checksRun;
    private static int checksFailed;
    private static String currentTest = "";

    private GPTests() {
    }

    private static void check(boolean condition, String description) {
        checksRun++;
        if (!condition) {
            checksFailed++;
            System.out.printf("%n    FAIL [%s] %s", currentTest, description);
        }
    }

    private static void checkNear(double actual, double expected, double tolerance,
                                  String description) {
        checksRun++;
        if (!(Math.abs(actual - expected) <= tolerance)) {
            checksFailed++;
            System.out.printf("%n    FAIL [%s] %s: got %g, expected %g",
                    currentTest, description, actual, expected);
        }
    }

    /* ------------------------------------------------------------------ */

    private static void rngIsReproducible() {
        Rng a = new Rng(42);
        Rng b = new Rng(42);
        for (int i = 0; i < 64; i++) {
            check(a.nextInt() == b.nextInt(), "same seed gives the same stream");
        }
        check(new Rng(42).nextInt() != new Rng(43).nextInt(), "different seeds differ");
    }

    /*
     * The C engine uses the same PCG32 construction. These values were taken
     * from it, so a drift in either implementation shows up here.
     */
    private static void rngMatchesTheCImplementation() {
        Rng rng = new Rng(42);
        int[] expected = {
            -881621216, -786293727, -754300823, -1876572578,
            -815464823, 1971234469, 1351393083, 267883417,
        };
        for (int value : expected) {
            check(rng.nextInt() == value, "PCG32 stream matches the C engine");
        }

        Rng doubles = new Rng(7);
        checkNear(doubles.nextDouble(), 0.045860798136809766, 1e-15, "first double for seed 7");
        checkNear(doubles.nextDouble(), 0.97260743096213009, 1e-15, "second double for seed 7");
    }

    private static void rngRespectsItsRanges() {
        Rng rng = new Rng(7);
        boolean sawZero = false;
        boolean sawTwo = false;
        for (int i = 0; i < 5000; i++) {
            int value = rng.nextInt(3);
            check(value >= 0 && value < 3, "nextInt(3) stays in range");
            sawZero |= value == 0;
            sawTwo |= value == 2;

            double d = rng.nextDouble();
            check(d >= 0.0 && d < 1.0, "nextDouble stays in [0, 1)");
            double r = rng.nextDouble(-2.0, 5.0);
            check(r >= -2.0 && r < 5.0, "nextDouble(lo, hi) stays in range");
        }
        check(sawZero && sawTwo, "nextInt(3) covers its range");
        check(rng.nextInt(1) == 0, "nextInt(1) is always 0");
        check(rng.nextInt(0) == 0, "nextInt(0) is always 0");
    }

    private static void primitivesAreProtected() {
        checkNear(Primitive.DIV.apply(new double[] {3.0, 0.0}), 1.0, 0.0, "division by zero");
        checkNear(Primitive.DIV.apply(new double[] {3.0, 2.0}), 1.5, 1e-12, "ordinary division");
        checkNear(Primitive.LOG.apply(new double[] {0.0}), 0.0, 0.0, "log of zero");
        checkNear(Primitive.SQRT.apply(new double[] {-4.0}), 2.0, 1e-12, "sqrt of a negative");
        check(Double.isFinite(Primitive.EXP.apply(new double[] {1e9})), "exp cannot overflow");

        check(Primitive.parseSet("add,mul,sin").size() == 3, "parses a function set");
        check(Primitive.parseSet("add,add").size() == 1, "collapses duplicates");
        check(Primitive.describe(Primitive.parseSet("add,mul")).equals("add,mul"), "describes a set");
        check(throwsIllegalArgument(() -> Primitive.parseSet("frobnicate")), "rejects unknown names");
        check(throwsIllegalArgument(() -> Primitive.parseSet("")), "rejects an empty set");
    }

    /** Builds (x0 * x0) + 3. */
    private static Node squarePlusThree() {
        return Node.of(Primitive.ADD,
                Node.of(Primitive.MUL, Node.variable(0), Node.variable(0)),
                Node.constant(3.0));
    }

    private static void treeBasics() {
        Node tree = squarePlusThree();
        check(Trees.size(tree) == 5, "size counts every node");
        check(Trees.depth(tree) == 2, "depth counts edges to the deepest leaf");
        check(Trees.countInternal(tree) == 2, "counts internal nodes");
        checkNear(Trees.eval(tree, new double[] {4.0}), 19.0, 1e-12, "evaluates at x = 4");
        checkNear(Trees.eval(tree, new double[] {-2.0}), 7.0, 1e-12, "evaluates at x = -2");
        check(Trees.format(tree, null).equals("((x0 * x0) + 3)"), "renders with default names");
        check(Trees.format(tree, new String[] {"temp"}).equals("((temp * temp) + 3)"),
                "renders with dataset names");
        check(tree.equals(squarePlusThree()), "structurally equal trees compare equal");

        check(throwsArity(() -> new Node.Application(Primitive.ADD, List.of(Node.variable(0)))),
                "an operator cannot be built with the wrong number of arguments");
    }

    private static void nodeAccessAndReplacement() {
        Node tree = squarePlusThree();
        check(Trees.nodeAt(tree, 0).equals(tree), "index 0 is the root");
        check(Trees.nodeAt(tree, 2).equals(Node.variable(0)), "index 2 is the first leaf");
        check(Trees.nodeAt(tree, 4).equals(Node.constant(3.0)), "index 4 is the constant");

        Node replaced = Trees.replaceAt(tree, 4, Node.variable(0));
        check(replaced.equals(Node.of(Primitive.ADD,
                        Node.of(Primitive.MUL, Node.variable(0), Node.variable(0)),
                        Node.variable(0))),
                "replacement rebuilds only the path to the changed node");
        check(tree.equals(squarePlusThree()), "the original tree is untouched");

        Node rootReplaced = Trees.replaceAt(tree, 0, Node.constant(1.0));
        check(rootReplaced.equals(Node.constant(1.0)), "the root itself can be replaced");

        check(Trees.internalIndices(tree).equals(List.of(0, 1)), "finds the internal nodes");
        check(Trees.constantIndices(tree).equals(List.of(4)), "finds the constant leaves");
        check(Trees.internalIndices(Node.variable(0)).isEmpty(),
                "a bare terminal has no internal nodes");
    }

    private static void randomIndexReachesEveryNode() {
        Node tree = squarePlusThree();
        Rng rng = new Rng(11);
        boolean[] hits = new boolean[Trees.size(tree)];
        for (int i = 0; i < 4000; i++) {
            hits[Trees.randomIndex(tree, rng, 0.0)] = true;
        }
        for (int i = 0; i < hits.length; i++) {
            check(hits[i], "random selection reaches node " + i);
        }

        // A bare terminal has no internal nodes, so the bias must not trap us.
        check(Trees.randomIndex(Node.variable(0), new Rng(3), 1.0) == 0,
                "internal bias falls back on a terminal-only tree");
    }

    private static void randomTreesRespectDepth() {
        GPSettings settings = new GPSettings();
        settings.initMinDepth = 2;
        settings.initMaxDepth = 5;
        GPTree factory = new GPTree(settings, 2, new Rng(99));
        for (int i = 0; i < 300; i++) {
            check(Trees.depth(factory.full(4)) == 4, "full trees hit the requested depth");
            check(Trees.depth(factory.grow(4)) <= 4, "grown trees stay within the budget");
            check(Trees.depth(factory.ramped()) <= 5, "ramped trees stay within the budget");
        }
    }

    private static void operatorsRespectTheDepthCeiling() {
        GPSettings settings = new GPSettings();
        settings.maxDepth = 5;
        settings.initMaxDepth = 4;
        Rng rng = new Rng(2024);
        GPTree factory = new GPTree(settings, 1, rng);

        for (int i = 0; i < 500; i++) {
            Node a = factory.ramped();
            Node b = factory.ramped();
            check(Trees.depth(factory.crossover(a, b)) <= settings.maxDepth,
                    "crossover respects the ceiling");
            check(Trees.depth(factory.subtreeMutation(a)) <= settings.maxDepth,
                    "subtree mutation respects the ceiling");
            check(Trees.depth(factory.pointMutation(a)) == Trees.depth(a),
                    "point mutation preserves the shape");
            check(Trees.size(factory.pointMutation(a)) == Trees.size(a),
                    "point mutation preserves the size");
            check(Trees.depth(factory.constantMutation(a, 0.5)) <= settings.maxDepth,
                    "constant mutation respects the ceiling");
        }
    }

    private static void simplification() {
        Node timesOnePlusZero = Node.of(Primitive.ADD,
                Node.of(Primitive.MUL, Node.variable(0), Node.constant(1.0)),
                Node.constant(0.0));
        check(Trees.simplify(timesOnePlusZero).equals(Node.variable(0)), "(x * 1) + 0 is x");

        check(Trees.simplify(Node.of(Primitive.SUB, Node.variable(0), Node.variable(0)))
                .equals(Node.constant(0.0)), "x - x is 0");
        check(Trees.simplify(Node.of(Primitive.DIV, Node.variable(0), Node.variable(0)))
                .equals(Node.constant(1.0)), "x / x is 1 under protected division");
        check(Trees.simplify(Node.of(Primitive.MUL, Node.constant(2.0), Node.constant(3.0)))
                .equals(Node.constant(6.0)), "constants fold");
        check(Trees.simplify(squarePlusThree()).equals(squarePlusThree()),
                "nothing is lost when there is nothing to simplify");
    }

    private static void simplificationPreservesSemantics() {
        GPSettings settings = new GPSettings();
        settings.functions = Primitive.parseSet("add,sub,mul,div,neg,abs,min,max");
        settings.integerConstants = true;
        settings.constantMin = -3.0;
        settings.constantMax = 3.0;
        settings.initMinDepth = 2;
        settings.initMaxDepth = 5;
        GPTree factory = new GPTree(settings, 1, new Rng(2024));

        for (int i = 0; i < 400; i++) {
            Node tree = factory.ramped();
            Node simplified = Trees.simplify(tree);
            for (int step = -20; step <= 20; step++) {
                double[] vars = {step * 0.37};
                checkNear(Trees.eval(simplified, vars), Trees.eval(tree, vars), 1e-9,
                        "simplified tree agrees with the original");
            }
            check(Trees.size(simplified) <= Trees.size(tree), "simplification never grows a tree");
        }
    }

    private static void datasetLoading() throws IOException {
        Path path = Files.createTempFile("gp-dataset", ".dat");
        try {
            Files.writeString(path, """
                    # a comment

                    width, height, area
                    1, 2, 2
                    3 4 12   # trailing comment
                    -1.5;2;-3
                    """);
            Dataset dataset = Dataset.load(path);
            check(dataset.rowCount() == 3, "reads every data row");
            check(dataset.variableCount() == 2, "infers the variable count");
            check(dataset.variableNames()[0].equals("width"), "reads the header names");
            check(dataset.targetName().equals("area"), "reads the target name");
            checkNear(dataset.inputRow(1)[0], 3.0, 0.0, "reads whitespace separated values");
            checkNear(dataset.target(1), 12.0, 0.0, "reads the target column");
            checkNear(dataset.inputRow(2)[0], -1.5, 0.0, "reads semicolon separated values");

            Files.writeString(path, "1 2\n3 4\n");
            dataset = Dataset.load(path);
            check(dataset.variableCount() == 1, "works without a header");
            check(dataset.variableNames()[0].equals("x0"), "falls back to generated names");

            Files.writeString(path, "1 2\n3 4 5\n");
            check(throwsIo(path), "rejects ragged rows");
            Files.writeString(path, "# nothing here\n");
            check(throwsIo(path), "rejects an empty dataset");
            Files.writeString(path, "1 oops\n");
            check(throwsIo(path), "rejects a non-numeric value in a data row");
        } finally {
            Files.deleteIfExists(path);
        }
    }

    private static void datasetSplitting() {
        double[][] inputs = new double[10][1];
        double[] targets = new double[10];
        for (int i = 0; i < 10; i++) {
            inputs[i][0] = i;
            targets[i] = i * 2;
        }
        Dataset source = new Dataset(inputs, targets, new String[] {"x0"}, "y");

        Dataset[] halves = source.split(0.7, new Rng(5));
        check(halves[0].rowCount() == 7, "training half has the requested size");
        check(halves[1].rowCount() == 3, "test half takes the remainder");

        double seen = 0.0;
        for (Dataset half : halves) {
            for (int i = 0; i < half.rowCount(); i++) {
                checkNear(half.target(i), half.inputRow(i)[0] * 2.0, 1e-12,
                        "rows keep their inputs and targets together");
                seen += half.inputRow(i)[0];
            }
        }
        checkNear(seen, 45.0, 1e-12, "every row survives the split exactly once");

        halves = source.split(1.0, new Rng(5));
        check(halves[0].rowCount() == 10 && halves[1].rowCount() == 0,
                "a fraction of 1 keeps everything for training");
    }

    private static void settingsParsingAndValidation() {
        GPSettings settings = GPSettings.parse(new String[] {
            "--pop-size", "250", "--metric", "mae", "--functions", "add,sin",
            "--linear-scaling", "data.dat",
        });
        check(settings.populationSize == 250, "parses an integer option");
        check(settings.metric == GPSettings.Metric.MAE, "parses the metric");
        check(settings.functions.size() == 2, "parses the function set");
        check(settings.linearScaling, "parses a flag");
        check(settings.datasetPath.equals("data.dat"), "parses the positional dataset");
        settings.validate();

        check(GPSettings.parse(new String[] {"--help"}) == null, "--help asks for usage");
        check(throwsIllegalArgument(() -> GPSettings.parse(new String[] {"--pop-size", "nope"})),
                "rejects a non-integer value");
        check(throwsIllegalArgument(() -> GPSettings.parse(new String[] {"--wat"})),
                "rejects an unknown option");
        check(throwsIllegalArgument(() -> GPSettings.parse(new String[] {"--pop-size"})),
                "rejects a missing value");

        GPSettings bad = new GPSettings();
        bad.datasetPath = "data.dat";
        bad.crossoverRate = 0.9;
        bad.subtreeMutationRate = 0.9;
        check(throwsIllegalArgument(bad::validate), "rejects operator rates above 1");

        GPSettings noDataset = new GPSettings();
        check(throwsIllegalArgument(noDataset::validate), "requires a dataset");

        GPSettings tooDeep = new GPSettings();
        tooDeep.datasetPath = "data.dat";
        tooDeep.initMaxDepth = tooDeep.maxDepth + 1;
        check(throwsIllegalArgument(tooDeep::validate), "rejects an init depth above the ceiling");
    }

    private static Dataset quadratic() {
        double[][] inputs = new double[19][1];
        double[] targets = new double[19];
        for (int i = 0; i < 19; i++) {
            double x = i - 9;
            inputs[i][0] = x;
            targets[i] = x * x + 3.0;
        }
        return new Dataset(inputs, targets, new String[] {"x0"}, "y");
    }

    private static void errorMetrics() {
        Dataset data = quadratic();
        Node tree = Node.of(Primitive.ADD,
                Node.of(Primitive.MUL, Node.variable(0), Node.variable(0)),
                Node.constant(3.0));
        checkNear(GPEvolve.error(tree, data, GPSettings.Metric.MAE, 0.0, 1.0), 0.0, 1e-12,
                "a perfect program has zero error");
        checkNear(GPEvolve.error(tree, data, GPSettings.Metric.RMSE, 1.0, 1.0), 1.0, 1e-12,
                "shifting every prediction by 1 gives an RMSE of 1");
        check(Double.isNaN(GPEvolve.error(tree, null, GPSettings.Metric.MAE, 0.0, 1.0)),
                "no data means no error value");
    }

    private static void searchSolvesAQuadratic() {
        GPSettings settings = new GPSettings();
        settings.populationSize = 400;
        settings.generations = 60;
        settings.reportEvery = 0;
        settings.targetError = 1e-6;
        settings.integerConstants = true;

        GPEvolve.Result result = new GPEvolve(settings, quadratic(), null, 12345).run(null);
        check(result.solved(), "the search reaches the target");
        check(result.trainError() <= settings.targetError, "the reported error meets the target");
        check(Trees.depth(result.best()) <= settings.maxDepth, "the winner respects the ceiling");
    }

    private static void runsAreReproducible() {
        GPSettings settings = new GPSettings();
        settings.populationSize = 120;
        settings.generations = 12;
        settings.reportEvery = 0;
        settings.targetError = 0.0;

        Dataset data = quadratic();
        GPEvolve.Result a = new GPEvolve(settings, data, null, 777).run(null);
        GPEvolve.Result b = new GPEvolve(settings, data, null, 777).run(null);
        check(a.best().equals(b.best()), "the same seed produces the same winner");
        checkNear(a.trainError(), b.trainError(), 0.0, "the same seed produces the same error");

        GPEvolve.Result c = new GPEvolve(settings, data, null, 778).run(null);
        check(!a.best().equals(c.best()) || a.trainError() != c.trainError(),
                "a different seed explores differently");
    }

    /* ------------------------------------------------------------------ */

    private static boolean throwsIllegalArgument(Runnable action) {
        try {
            action.run();
            return false;
        } catch (IllegalArgumentException e) {
            return true;
        }
    }

    private static boolean throwsArity(Runnable action) {
        return throwsIllegalArgument(action);
    }

    private static boolean throwsIo(Path path) {
        try {
            Dataset.load(path);
            return false;
        } catch (IOException e) {
            return true;
        }
    }

    private interface TestBody {
        void run() throws Exception;
    }

    private record TestCase(String name, TestBody body) {
    }

    public static void main(String[] args) {
        List<TestCase> tests = List.of(
                new TestCase("rng is reproducible", GPTests::rngIsReproducible),
                new TestCase("rng matches the C implementation", GPTests::rngMatchesTheCImplementation),
                new TestCase("rng respects its ranges", GPTests::rngRespectsItsRanges),
                new TestCase("primitives are protected", GPTests::primitivesAreProtected),
                new TestCase("tree construction and evaluation", GPTests::treeBasics),
                new TestCase("node access and replacement", GPTests::nodeAccessAndReplacement),
                new TestCase("random indices reach every node", GPTests::randomIndexReachesEveryNode),
                new TestCase("random trees respect depth limits", GPTests::randomTreesRespectDepth),
                new TestCase("operators respect the depth ceiling", GPTests::operatorsRespectTheDepthCeiling),
                new TestCase("simplification rules", GPTests::simplification),
                new TestCase("simplification preserves semantics", GPTests::simplificationPreservesSemantics),
                new TestCase("dataset loading", GPTests::datasetLoading),
                new TestCase("dataset splitting", GPTests::datasetSplitting),
                new TestCase("settings parsing and validation", GPTests::settingsParsingAndValidation),
                new TestCase("error metrics", GPTests::errorMetrics),
                new TestCase("search solves a quadratic", GPTests::searchSolvesAQuadratic),
                new TestCase("runs are reproducible", GPTests::runsAreReproducible));

        int failedCases = 0;
        for (TestCase test : tests) {
            currentTest = test.name();
            int before = checksFailed;
            System.out.printf("  %-46s", test.name());
            try {
                test.body().run();
            } catch (Exception e) {
                checksRun++;
                checksFailed++;
                System.out.printf("%n    FAIL [%s] threw %s", test.name(), e);
            }
            System.out.println(checksFailed == before ? " ok" : " FAILED");
            if (checksFailed != before) {
                failedCases++;
            }
        }

        System.out.printf("%n%d test cases, %d checks, %d failures%n",
                tests.size(), checksRun, checksFailed);
        System.exit(failedCases == 0 ? 0 : 1);
    }
}
