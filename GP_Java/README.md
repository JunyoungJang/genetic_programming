# GP_Java — the Java port

The same algorithm as [`GP_C`](../GP_C), written idiomatically for a modern
JDK. It needs Java 17 or newer and nothing else; the original port required
Stanford's `acm` library, which is why it no longer compiled anywhere.

```bash
make            # builds build/gp.jar
make test       # runs the unit tests
make run        # solves the bundled quadratic dataset
make clean
```

## Usage

```console
$ java -jar build/gp.jar ../GP_C/data/quadratic.dat
$ java -jar build/gp.jar --runs 10 --quiet ../GP_C/data/koza_poly.dat
$ java -jar build/gp.jar --help
```

The options, the dataset format, and the exit codes are identical to the C
engine, so [`GP_C/README.md`](../GP_C/README.md) applies here too. Datasets are
shared rather than duplicated.

## Immutable trees

The one substantive design difference from the C engine is that nodes are
immutable records:

```java
public sealed interface Node {
    record Constant(double value) implements Node {}
    record Variable(int index) implements Node {}
    record Application(Primitive op, List<Node> args) implements Node {}
}
```

"Modifying" a tree means building a new root that shares every subtree outside
the path to the changed node:

```java
Node child = Trees.replaceAt(parent, cutIndex, Trees.nodeAt(donor, graftIndex));
```

This is what makes the port safe rather than merely fixed. The original
`Crossover` mutated nodes in place, which let two individuals end up pointing
at the same subtree and let an operator node lose a child and be reinterpreted
as a terminal by `eval`. Neither is expressible here: `Application` rejects an
argument list that does not match the primitive's arity, and no existing node is
ever written to. Structural `equals` comes free with records, which the
simplifier uses to recognise `x - x` and `x / x`.

## Source layout

| File | Responsibility |
| --- | --- |
| `src/gp/Rng.java` | PCG32, matching the C engine's stream bit for bit |
| `src/gp/Primitive.java` | The protected primitives, as an enum |
| `src/gp/Node.java` | The immutable tree representation |
| `src/gp/Trees.java` | Evaluation, node access, replacement, rendering, simplification |
| `src/gp/Dataset.java` | Dataset parsing and the train/test split |
| `src/gp/GPSettings.java` | Command line parsing and validation |
| `src/gp/GPTree.java` | Random tree construction and the genetic operators |
| `src/gp/GPEvolve.java` | The evolutionary loop and the CLI entry point |
| `src/gp/Format.java` | `%g`-style number formatting, so output matches the C engine |
| `test/gp/GPTests.java` | The unit tests |
| `legacy/` | The original 2013 classes, unchanged |

`GPSettings`, `GPTree` and `GPEvolve` keep the names from the 2013 version;
their responsibilities are the ones the original README described, now with
runtime configuration and without the in-place mutation.

## Cross-checking against the C engine

Both engines seed the same PCG32 construction, and `GPTests` pins the first
eight outputs for seed 42 and the first two doubles for seed 7. The C suite
asserts the identical values. If either implementation's generator drifts, both
suites fail and say so.

In practice the two engines track each other closely: with the same seed and
settings they report the same best error at generation 0 and follow similar
trajectories, though floating-point ordering means the runs are not guaranteed
to stay identical.
