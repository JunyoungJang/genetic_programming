package gp;

import java.util.ArrayList;
import java.util.List;

/**
 * Builds random program trees and applies the genetic operators to them.
 *
 * <p>Every operator returns a new tree; nothing is modified in place. The
 * operators that can deepen a tree retry a few times and fall back to the
 * parent rather than letting an individual grow past the depth ceiling, which
 * is what let the original implementation bloat without bound.
 */
public final class GPTree {

    /** How many times an operator retries before giving up on the depth limit. */
    private static final int OPERATOR_ATTEMPTS = 8;

    private final GPSettings settings;
    private final int variableCount;
    private final Rng rng;

    public GPTree(GPSettings settings, int variableCount, Rng rng) {
        this.settings = settings;
        this.variableCount = variableCount;
        this.rng = rng;
    }

    public Node randomTerminal() {
        if (variableCount <= 0 || rng.nextDouble() < settings.constantProbability) {
            double value = rng.nextDouble(settings.constantMin, settings.constantMax);
            return new Node.Constant(settings.integerConstants ? Math.rint(value) : value);
        }
        return new Node.Variable(rng.nextInt(variableCount));
    }

    private Primitive randomPrimitive() {
        return settings.functions.get(rng.nextInt(settings.functions.size()));
    }

    private Node build(Primitive op, java.util.function.IntFunction<Node> childFactory) {
        List<Node> args = new ArrayList<>(op.arity());
        for (int i = 0; i < op.arity(); i++) {
            args.add(childFactory.apply(i));
        }
        return new Node.Application(op, args);
    }

    /** Koza's "grow": branches may stop early, giving irregular shapes. */
    public Node grow(int maxDepth) {
        if (maxDepth <= 0 || rng.nextBoolean()) {
            return randomTerminal();
        }
        return build(randomPrimitive(), i -> grow(maxDepth - 1));
    }

    /** Koza's "full": every branch runs to exactly {@code depth}. */
    public Node full(int depth) {
        if (depth <= 0) {
            return randomTerminal();
        }
        return build(randomPrimitive(), i -> full(depth - 1));
    }

    /** Ramped half-and-half: a random depth in range, half grown and half full. */
    public Node ramped() {
        int span = settings.initMaxDepth - settings.initMinDepth + 1;
        int depth = settings.initMinDepth + rng.nextInt(span);
        return rng.nextBoolean() ? full(depth) : grow(depth);
    }

    public Node crossover(Node parent, Node donor) {
        for (int attempt = 0; attempt < OPERATOR_ATTEMPTS; attempt++) {
            int cut = Trees.randomIndex(parent, rng, settings.internalBias);
            int graft = Trees.randomIndex(donor, rng, settings.internalBias);
            Node child = Trees.replaceAt(parent, cut, Trees.nodeAt(donor, graft));
            if (Trees.depth(child) <= settings.maxDepth) {
                return child;
            }
        }
        return parent;
    }

    public Node subtreeMutation(Node parent) {
        for (int attempt = 0; attempt < OPERATOR_ATTEMPTS; attempt++) {
            int cut = Trees.randomIndex(parent, rng, settings.internalBias);
            Node fresh = grow(1 + rng.nextInt(settings.initMaxDepth));
            Node child = Trees.replaceAt(parent, cut, fresh);
            if (Trees.depth(child) <= settings.maxDepth) {
                return child;
            }
        }
        return parent;
    }

    /**
     * Swaps one symbol for another of the same arity, keeping the shape. The
     * change is small, which makes it a useful complement to subtree mutation.
     */
    public Node pointMutation(Node parent) {
        int index = rng.nextInt(Trees.size(parent));
        Node target = Trees.nodeAt(parent, index);

        if (target instanceof Node.Application application) {
            List<Primitive> candidates = new ArrayList<>();
            for (Primitive candidate : settings.functions) {
                if (candidate != application.op() && candidate.arity() == application.op().arity()) {
                    candidates.add(candidate);
                }
            }
            if (candidates.isEmpty()) {
                return parent;
            }
            Primitive replacement = candidates.get(rng.nextInt(candidates.size()));
            return Trees.replaceAt(parent, index,
                    new Node.Application(replacement, application.args()));
        }
        return Trees.replaceAt(parent, index, randomTerminal());
    }

    /**
     * Numeric mutation in the spirit of Evett and Fernandez: nudge one embedded
     * constant by a Gaussian step. Falls back to subtree mutation when the tree
     * holds no constants to tune.
     */
    public Node constantMutation(Node parent, double sigma) {
        List<Integer> constants = Trees.constantIndices(parent);
        if (constants.isEmpty()) {
            return subtreeMutation(parent);
        }

        int index = constants.get(rng.nextInt(constants.size()));
        Node.Constant target = (Node.Constant) Trees.nodeAt(parent, index);
        double value = target.value() + rng.nextGaussian(0.0, Math.max(sigma, 1e-9));
        if (!Double.isFinite(value)) {
            value = 0.0;
        }
        if (settings.integerConstants) {
            value = Math.rint(value);
        }
        return Trees.replaceAt(parent, index, new Node.Constant(value));
    }
}
