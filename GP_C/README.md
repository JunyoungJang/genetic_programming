# GP_C — the C engine

The primary implementation. Builds with any C11 compiler and libm; there are no
other dependencies.

```bash
make            # builds ./gp
make test       # runs the unit tests
make asan       # runs the tests and a demo under ASan/UBSan
make clean
```

## Usage

```console
$ ./gp data/quadratic.dat
$ ./gp --runs 10 --quiet data/koza_poly.dat
$ ./gp --functions add,sub,mul,div,sin,cos --train-fraction 0.75 data/noisy_sine.dat
$ ./gp --help
```

The only required argument is a dataset: whitespace- or comma-separated rows
whose last column is the target and whose earlier columns are input variables.
Blank lines and `#` comments are ignored, and a leading row of non-numeric
fields is taken as column names.

Exit status is `0` when at least one run reached the target error, `2` when the
search finished without reaching it, and `1` when the program could not start
at all.

### Options worth knowing

| Option | Why you would reach for it |
| --- | --- |
| `--linear-scaling` | Fits `y ~ a + b * program` before scoring. A program with the right shape but the wrong amplitude then scores well instead of being discarded. Often the difference between solving a problem and stalling. |
| `--parsimony X` | Adds `X` per node to the error. Keeps solutions small and readable; `0.001` is a reasonable starting point. |
| `--functions LIST` | Adds primitives such as `sin`, `exp`, `sqrt`. Only include what the problem plausibly needs — a larger set is a larger search space. |
| `--integer-constants` | Restricts random constants to whole numbers. Much faster when you expect an integer-coefficient answer. |
| `--train-fraction 0.75` | Holds out a quarter of the rows and reports the error on them, so you can tell fitting from memorising. |
| `--runs 10` | Runs the search ten times from different seeds and reports how often it succeeded. GP is stochastic; one run tells you little. |
| `--seed N` | Reproduces an exact run. The default seed is fixed, so repeated invocations agree unless you pass `--seed random`. |
| `--history` | Prints the best-of-generation error as CSV, ready to plot. |

Run `./gp --help` for the full list.

## Bundled datasets

| File | Formula | Notes |
| --- | --- | --- |
| `data/quadratic.dat` | `x*x/2 + 1.5` | The original 2013 problem. Needs the fractional constants 0.5 and 1.5, so it is harder than it looks. |
| `data/koza_poly.dat` | `x^4 + x^3 + x^2 + x` | A standard benchmark from the GP literature. |
| `data/rectangle.dat` | `w*h` | Two variables; solved almost immediately. |
| `data/noisy_sine.dat` | `sin(t)` plus noise | Needs `--functions add,sub,mul,div,sin`. The error floors at the noise level, which is the correct answer. |

All four were produced by [`gpgen`](../input_generator); the header comment in
each file records the formula it came from.

## Source layout

| File | Responsibility |
| --- | --- |
| `src/gp_rng.[ch]` | PCG32 stream, so a seed means the same thing on every platform |
| `src/gp_function.[ch]` | The protected primitives and the per-run function set |
| `src/gp_tree.[ch]` | Program trees: construction, evaluation, random node selection |
| `src/gp_dataset.[ch]` | Dataset parsing and the train/test split |
| `src/gp_simplify.[ch]` | Algebraic tidy-up of the reported solution |
| `src/gp_config.[ch]` | Command line parsing and validation |
| `src/gp_engine.[ch]` | The evolutionary loop |
| `src/main.c` | The command line front end |
| `tests/test_gp.c` | The unit tests |
| `legacy/` | The original 2013 `gp.c`, unchanged |

### A note on tree surgery

Random node selection returns a *slot*: the address of the pointer that holds
the chosen node, which is either a parent's child pointer or the address of the
root pointer itself. Splicing a subtree in is then the same operation
everywhere in the tree, with no special case for the root:

```c
GpNode **slot = gp_tree_random_slot(&child, &rng, internal_bias);

gp_tree_free(*slot);
*slot = gp_tree_clone(donor_subtree);
```

That is what removes the class of bug the original crossover had, where an
operator node could end up with a missing argument and be silently reread as a
terminal.

### A note on simplification

`gp_simplify()` runs only on the individual being reported, never on the
population, so it cannot influence the search. Every rewrite it applies is
exact under the protected primitive semantics — including `x / x = 1`, which
holds because protected division returns 1 for a divisor inside the guard band
and ordinary division returns 1 for equal non-zero values. A test evaluates 400
random trees before and after simplification at 41 points each to confirm the
two agree.
