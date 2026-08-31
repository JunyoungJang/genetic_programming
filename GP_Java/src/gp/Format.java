package gp;

/**
 * Number formatting that mirrors C's {@code %g}.
 *
 * <p>Java's {@code %g} always pads the mantissa to the full precision, so an
 * exact zero prints as {@code 0.00000}. Trimming keeps the two engines'
 * output comparable and the reported expressions readable.
 */
final class Format {

    private Format() {
    }

    static String g(double value) {
        if (value == 0.0) {
            return "0";
        }
        if (!Double.isFinite(value)) {
            return Double.toString(value);
        }

        String text = String.format("%.6g", value);
        int exponentAt = text.indexOf('e');
        if (exponentAt < 0) {
            exponentAt = text.indexOf('E');
        }
        if (exponentAt < 0) {
            return stripTrailingZeros(text);
        }
        return stripTrailingZeros(text.substring(0, exponentAt)) + "e" + text.substring(exponentAt + 1);
    }

    private static String stripTrailingZeros(String text) {
        if (text.indexOf('.') < 0) {
            return text;
        }
        int end = text.length();
        while (end > 0 && text.charAt(end - 1) == '0') {
            end--;
        }
        if (end > 0 && text.charAt(end - 1) == '.') {
            end--;
        }
        return text.substring(0, end);
    }
}
