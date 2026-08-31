package gp;

import java.util.List;

/**
 * A node of an evolved program tree.
 *
 * <p>Nodes are immutable and structurally shared. The original implementation
 * mutated nodes in place during crossover, which let two individuals end up
 * pointing at the same subtree and let an operator node lose a child and be
 * silently reinterpreted as a terminal. With immutable nodes neither is
 * expressible: an operator always has exactly as many arguments as its arity,
 * and "modifying" a tree means building a new root that shares everything
 * outside the changed path.
 */
public sealed interface Node {

    record Constant(double value) implements Node {
    }

    record Variable(int index) implements Node {
    }

    record Application(Primitive op, List<Node> args) implements Node {
        public Application {
            args = List.copyOf(args);
            if (args.size() != op.arity()) {
                throw new IllegalArgumentException(
                        op.id() + " takes " + op.arity() + " arguments, got " + args.size());
            }
        }
    }

    default int arity() {
        return this instanceof Application application ? application.op().arity() : 0;
    }

    default boolean isLeaf() {
        return arity() == 0;
    }

    static Node of(Primitive op, Node... args) {
        return new Application(op, List.of(args));
    }

    static Node constant(double value) {
        return new Constant(value);
    }

    static Node variable(int index) {
        return new Variable(index);
    }
}
