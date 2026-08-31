package gp;

import java.util.ArrayList;
import java.util.List;

/** Operations over immutable {@link Node} trees. */
public final class Trees {

    private Trees() {
    }

    public static int size(Node node) {
        if (node instanceof Node.Application application) {
            int total = 1;
            for (Node arg : application.args()) {
                total += size(arg);
            }
            return total;
        }
        return 1;
    }

    /** Depth with a bare terminal counting as 0, as in the original code. */
    public static int depth(Node node) {
        if (node instanceof Node.Application application) {
            int best = 0;
            for (Node arg : application.args()) {
                best = Math.max(best, depth(arg) + 1);
            }
            return best;
        }
        return 0;
    }

    public static double eval(Node node, double[] vars) {
        if (node instanceof Node.Constant constant) {
            return constant.value();
        }
        if (node instanceof Node.Variable variable) {
            return vars[variable.index()];
        }
        Node.Application application = (Node.Application) node;
        double[] args = new double[application.op().arity()];
        for (int i = 0; i < args.length; i++) {
            args[i] = eval(application.args().get(i), vars);
        }
        double result = application.op().apply(args);
        /*
         * Overflow can still escape an individual primitive, for instance
         * through repeated squaring. Collapsing it here stops one bad row from
         * turning a fitness value into NaN, which would break every comparison
         * selection makes.
         */
        return Double.isFinite(result) ? result : 0.0;
    }

    public static int countInternal(Node node) {
        if (node instanceof Node.Application application) {
            int total = 1;
            for (Node arg : application.args()) {
                total += countInternal(arg);
            }
            return total;
        }
        return 0;
    }

    /** Preorder indices of the internal nodes, empty for a bare terminal. */
    public static List<Integer> internalIndices(Node root) {
        List<Integer> indices = new ArrayList<>();
        collectInternal(root, new int[1], indices);
        return indices;
    }

    private static void collectInternal(Node node, int[] counter, List<Integer> out) {
        int index = counter[0]++;
        if (node instanceof Node.Application application) {
            out.add(index);
            for (Node arg : application.args()) {
                collectInternal(arg, counter, out);
            }
        }
    }

    /**
     * Picks a preorder node index uniformly at random. With probability
     * {@code internalBias} the choice is restricted to internal nodes, which
     * keeps crossover from almost always swapping single leaves.
     */
    public static int randomIndex(Node root, Rng rng, double internalBias) {
        if (rng.nextDouble() < internalBias) {
            List<Integer> internal = internalIndices(root);
            if (!internal.isEmpty()) {
                return internal.get(rng.nextInt(internal.size()));
            }
        }
        return rng.nextInt(size(root));
    }

    /** Preorder indices of the constant leaves, for numeric mutation. */
    public static List<Integer> constantIndices(Node root) {
        List<Integer> indices = new ArrayList<>();
        collectConstants(root, new int[1], indices);
        return indices;
    }

    private static void collectConstants(Node node, int[] counter, List<Integer> out) {
        int index = counter[0]++;
        if (node instanceof Node.Constant) {
            out.add(index);
        } else if (node instanceof Node.Application application) {
            for (Node arg : application.args()) {
                collectConstants(arg, counter, out);
            }
        }
    }

    /** The node at a preorder index. */
    public static Node nodeAt(Node root, int index) {
        Node found = find(root, new int[] {0}, index);
        if (found == null) {
            throw new IndexOutOfBoundsException("no node at index " + index);
        }
        return found;
    }

    private static Node find(Node node, int[] counter, int target) {
        if (counter[0]++ == target) {
            return node;
        }
        if (node instanceof Node.Application application) {
            for (Node arg : application.args()) {
                Node found = find(arg, counter, target);
                if (found != null) {
                    return found;
                }
            }
        }
        return null;
    }

    /**
     * Returns a tree in which the node at {@code index} has been replaced.
     * Everything outside the path to that node is shared with {@code root}.
     */
    public static Node replaceAt(Node root, int index, Node replacement) {
        Replacer replacer = new Replacer(index, replacement);
        Node result = replacer.visit(root);
        if (!replacer.done) {
            throw new IndexOutOfBoundsException("no node at index " + index);
        }
        return result;
    }

    private static final class Replacer {
        private final int target;
        private final Node replacement;
        private int counter;
        private boolean done;

        Replacer(int target, Node replacement) {
            this.target = target;
            this.replacement = replacement;
        }

        Node visit(Node node) {
            if (counter++ == target) {
                done = true;
                return replacement;
            }
            if (!(node instanceof Node.Application application)) {
                return node;
            }
            List<Node> args = application.args();
            for (int i = 0; i < args.size(); i++) {
                Node rebuilt = visit(args.get(i));
                if (done) {
                    List<Node> updated = new ArrayList<>(args);
                    updated.set(i, rebuilt);
                    return new Node.Application(application.op(), updated);
                }
            }
            return node;
        }
    }

    public static String format(Node node, String[] varNames) {
        StringBuilder out = new StringBuilder();
        render(node, varNames, out);
        return out.toString();
    }

    private static void render(Node node, String[] varNames, StringBuilder out) {
        if (node instanceof Node.Constant constant) {
            out.append(Format.g(constant.value()));
            return;
        }
        if (node instanceof Node.Variable variable) {
            int index = variable.index();
            out.append(varNames != null && index < varNames.length ? varNames[index] : "x" + index);
            return;
        }

        Node.Application application = (Node.Application) node;
        Primitive op = application.op();
        if (op.arity() == 2 && op.symbol() != null) {
            out.append('(');
            render(application.args().get(0), varNames, out);
            out.append(' ').append(op.symbol()).append(' ');
            render(application.args().get(1), varNames, out);
            out.append(')');
            return;
        }
        out.append(op.id()).append('(');
        for (int i = 0; i < application.args().size(); i++) {
            if (i > 0) {
                out.append(", ");
            }
            render(application.args().get(i), varNames, out);
        }
        out.append(')');
    }

    /**
     * Algebraic tidy-up used when reporting a solution. Every rewrite is exact
     * under the protected primitive semantics, so the simplified tree computes
     * exactly what the evolved one computed; the search itself is untouched.
     */
    public static Node simplify(Node node) {
        if (!(node instanceof Node.Application application)) {
            return node;
        }

        List<Node> args = new ArrayList<>(application.args().size());
        boolean allConstant = true;
        for (Node arg : application.args()) {
            Node simplified = simplify(arg);
            args.add(simplified);
            allConstant &= simplified instanceof Node.Constant;
        }

        Primitive op = application.op();
        Node rebuilt = new Node.Application(op, args);

        if (allConstant) {
            double folded = eval(rebuilt, new double[0]);
            if (Double.isFinite(folded)) {
                return new Node.Constant(folded);
            }
        }

        Node left = args.get(0);
        Node right = args.size() > 1 ? args.get(1) : null;

        switch (op) {
            case ADD -> {
                if (isConstant(right, 0.0)) {
                    return left;
                }
                if (isConstant(left, 0.0)) {
                    return right;
                }
            }
            case SUB -> {
                if (isConstant(right, 0.0)) {
                    return left;
                }
                if (left.equals(right)) {
                    return new Node.Constant(0.0);
                }
            }
            case MUL -> {
                if (isConstant(right, 1.0)) {
                    return left;
                }
                if (isConstant(left, 1.0)) {
                    return right;
                }
                if (isConstant(left, 0.0) || isConstant(right, 0.0)) {
                    return new Node.Constant(0.0);
                }
            }
            case DIV -> {
                if (isConstant(right, 1.0)) {
                    return left;
                }
                // x / x is 1 for every x: ordinary division of equal non-zero
                // values gives 1, and the protected branch also returns 1.
                if (left.equals(right)) {
                    return new Node.Constant(1.0);
                }
                // A divisor inside the protected guard band always yields 1,
                // whatever the numerator evaluates to.
                if (right instanceof Node.Constant divisor && Math.abs(divisor.value()) < 1e-9) {
                    return new Node.Constant(1.0);
                }
            }
            case MIN, MAX -> {
                if (left.equals(right)) {
                    return left;
                }
            }
            case NEG -> {
                if (left instanceof Node.Application inner && inner.op() == Primitive.NEG) {
                    return inner.args().get(0);
                }
            }
            case ABS -> {
                if (left instanceof Node.Application inner
                        && (inner.op() == Primitive.ABS || inner.op() == Primitive.NEG)) {
                    return inner.op() == Primitive.ABS
                            ? left
                            : simplify(Node.of(Primitive.ABS, inner.args().get(0)));
                }
            }
            case SQUARE -> {
                if (left instanceof Node.Application inner && inner.op() == Primitive.NEG) {
                    return simplify(Node.of(Primitive.SQUARE, inner.args().get(0)));
                }
            }
            default -> {
                // No identity worth applying.
            }
        }

        return rebuilt;
    }

    private static boolean isConstant(Node node, double value) {
        return node instanceof Node.Constant constant && constant.value() == value;
    }
}
