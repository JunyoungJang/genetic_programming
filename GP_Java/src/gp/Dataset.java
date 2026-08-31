package gp;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Training data.
 *
 * <p>Rows are whitespace- or comma-separated numbers whose last column is the
 * target and whose earlier columns are input variables. The variable count and
 * the row count both come from the file, so a multi-variable problem needs no
 * code change; the original settings class hard-coded 19 rows of one variable
 * as Java arrays.
 */
public final class Dataset {

    private final double[][] inputs;
    private final double[] targets;
    private final String[] variableNames;
    private final String targetName;

    public Dataset(double[][] inputs, double[] targets, String[] variableNames, String targetName) {
        if (inputs.length != targets.length) {
            throw new IllegalArgumentException("inputs and targets differ in length");
        }
        this.inputs = inputs;
        this.targets = targets;
        this.variableNames = variableNames;
        this.targetName = targetName;
    }

    public int rowCount() {
        return targets.length;
    }

    public int variableCount() {
        return variableNames.length;
    }

    public double[] inputRow(int row) {
        return inputs[row];
    }

    public double target(int row) {
        return targets[row];
    }

    public String[] variableNames() {
        return variableNames.clone();
    }

    public String targetName() {
        return targetName;
    }

    public static Dataset load(Path path) throws IOException {
        List<String> lines = Files.readAllLines(path, StandardCharsets.UTF_8);
        List<double[]> rows = new ArrayList<>();
        List<Double> targets = new ArrayList<>();
        String[] names = null;
        String target = "y";
        int variableCount = -1;

        for (int lineNo = 0; lineNo < lines.size(); lineNo++) {
            String line = lines.get(lineNo);
            int comment = line.indexOf('#');
            if (comment >= 0) {
                line = line.substring(0, comment);
            }
            String[] fields = line.trim().split("[\\s,;]+");
            if (fields.length == 1 && fields[0].isEmpty()) {
                continue;
            }
            if (fields.length < 2) {
                throw new IOException(path + ":" + (lineNo + 1)
                        + ": expected at least 2 columns (inputs then target), found "
                        + fields.length);
            }

            if (variableCount < 0 && isHeader(fields)) {
                names = Arrays.copyOf(fields, fields.length - 1);
                target = fields[fields.length - 1];
                variableCount = fields.length - 1;
                continue;
            }
            if (variableCount < 0) {
                variableCount = fields.length - 1;
            } else if (fields.length - 1 != variableCount) {
                throw new IOException(path + ":" + (lineNo + 1) + ": row has "
                        + fields.length + " columns but " + (variableCount + 1)
                        + " were expected");
            }

            double[] row = new double[variableCount];
            for (int i = 0; i < fields.length; i++) {
                double value;
                try {
                    value = Double.parseDouble(fields[i]);
                } catch (NumberFormatException e) {
                    throw new IOException(path + ":" + (lineNo + 1) + ": '" + fields[i]
                            + "' is not a number");
                }
                if (i == fields.length - 1) {
                    targets.add(value);
                } else {
                    row[i] = value;
                }
            }
            rows.add(row);
        }

        if (rows.isEmpty()) {
            throw new IOException(path + " contains no data rows");
        }

        if (names == null) {
            names = new String[variableCount];
            for (int i = 0; i < variableCount; i++) {
                names[i] = "x" + i;
            }
        }

        double[] targetArray = new double[targets.size()];
        for (int i = 0; i < targetArray.length; i++) {
            targetArray[i] = targets.get(i);
        }
        return new Dataset(rows.toArray(new double[0][]), targetArray, names, target);
    }

    /*
     * A header is a row in which no field is a number. Requiring every field to
     * be non-numeric keeps a typo in an otherwise numeric row ("1 oops") from
     * being silently swallowed as column names.
     */
    private static boolean isHeader(String[] fields) {
        for (String field : fields) {
            try {
                Double.parseDouble(field);
                return false;
            } catch (NumberFormatException ignored) {
                // Keep looking.
            }
        }
        return true;
    }

    /**
     * Randomly partitions the rows into a training set and a held-out test set.
     * A fraction of 1.0 puts everything in the training half.
     */
    public Dataset[] split(double trainFraction, Rng rng) {
        int trainRows = (int) Math.round(rowCount() * trainFraction);
        trainRows = Math.max(1, Math.min(rowCount(), trainRows));

        int[] order = new int[rowCount()];
        for (int i = 0; i < order.length; i++) {
            order[i] = i;
        }
        if (trainRows < rowCount()) {
            for (int i = order.length - 1; i > 0; i--) {
                int j = rng.nextInt(i + 1);
                int tmp = order[i];
                order[i] = order[j];
                order[j] = tmp;
            }
        }

        return new Dataset[] {
                subset(order, 0, trainRows),
                subset(order, trainRows, rowCount() - trainRows),
        };
    }

    private Dataset subset(int[] order, int from, int count) {
        double[][] rows = new double[count][];
        double[] values = new double[count];
        for (int i = 0; i < count; i++) {
            rows[i] = inputs[order[from + i]];
            values[i] = targets[order[from + i]];
        }
        return new Dataset(rows, values, variableNames, targetName);
    }
}
