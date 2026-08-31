package gp;

import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * The primitives an evolved program may use.
 *
 * <p>Every primitive is total: it returns a finite value for any finite input,
 * so a single division by zero cannot poison a whole run.
 */
public enum Primitive {

    ADD("add", "+", 2, a -> a[0] + a[1]),
    SUB("sub", "-", 2, a -> a[0] - a[1]),
    MUL("mul", "*", 2, a -> a[0] * a[1]),
    DIV("div", "/", 2, a -> Math.abs(a[1]) < Guard.EPSILON ? 1.0 : a[0] / a[1]),
    MIN("min", null, 2, a -> Math.min(a[0], a[1])),
    MAX("max", null, 2, a -> Math.max(a[0], a[1])),
    NEG("neg", null, 1, a -> -a[0]),
    ABS("abs", null, 1, a -> Math.abs(a[0])),
    SQRT("sqrt", null, 1, a -> Math.sqrt(Math.abs(a[0]))),
    SQUARE("square", null, 1, a -> a[0] * a[0]),
    EXP("exp", null, 1,
            a -> Math.exp(Math.max(-Guard.EXP_LIMIT, Math.min(Guard.EXP_LIMIT, a[0])))),
    LOG("log", null, 1,
            a -> Math.abs(a[0]) < Guard.EPSILON ? 0.0 : Math.log(Math.abs(a[0]))),
    SIN("sin", null, 1, a -> Math.sin(a[0])),
    COS("cos", null, 1, a -> Math.cos(a[0])),
    TANH("tanh", null, 1, a -> Math.tanh(a[0]));

    /**
     * Bounds used by the protected primitives. They live in a nested class
     * because an enum constant's initialiser cannot reference a static field of
     * its own enum.
     */
    private static final class Guard {
        /** Guard band around zero for the operations that are undefined there. */
        static final double EPSILON = 1e-9;

        /** {@code Math.exp} overflows past ~709; stop well before that. */
        static final double EXP_LIMIT = 32.0;

        private Guard() {
        }
    }

    @FunctionalInterface
    private interface Operation {
        double apply(double[] args);
    }

    private final String id;
    private final String symbol;
    private final int arity;
    private final Operation operation;

    Primitive(String id, String symbol, int arity, Operation operation) {
        this.id = id;
        this.symbol = symbol;
        this.arity = arity;
        this.operation = operation;
    }

    public String id() {
        return id;
    }

    /** Infix symbol for binary operators, or {@code null} when printed as a call. */
    public String symbol() {
        return symbol;
    }

    public int arity() {
        return arity;
    }

    public double apply(double[] args) {
        return operation.apply(args);
    }

    public static Primitive byId(String id) {
        for (Primitive p : values()) {
            if (p.id.equals(id)) {
                return p;
            }
        }
        throw new IllegalArgumentException("unknown primitive '" + id + "'");
    }

    public static List<Primitive> defaultSet() {
        return List.of(ADD, SUB, MUL, DIV);
    }

    /** Parses a comma separated list such as {@code "add,sub,mul,div,sin"}. */
    public static List<Primitive> parseSet(String spec) {
        Set<Primitive> unique = new LinkedHashSet<>();
        for (String token : spec.split(",")) {
            String trimmed = token.trim().toLowerCase(Locale.ROOT);
            if (!trimmed.isEmpty()) {
                unique.add(byId(trimmed));
            }
        }
        if (unique.isEmpty()) {
            throw new IllegalArgumentException("the function set is empty");
        }
        return List.copyOf(unique);
    }

    public static String describe(List<Primitive> set) {
        List<String> ids = new ArrayList<>(set.size());
        for (Primitive p : set) {
            ids.add(p.id);
        }
        return String.join(",", ids);
    }
}
