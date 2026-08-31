#include "gp_dataset.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GP_MAX_COLUMNS 256

void
gp_dataset_init(GpDataset *ds)
{
	memset(ds, 0, sizeof(*ds));
}

void
gp_dataset_free(GpDataset *ds)
{
	int i;

	if (ds == NULL)
		return;

	free(ds->x);
	free(ds->y);
	if (ds->var_names != NULL) {
		for (i = 0; i < ds->n_vars; i++)
			free(ds->var_names[i]);
		free(ds->var_names);
	}
	free(ds->target_name);
	gp_dataset_init(ds);
}

const double *
gp_dataset_row(const GpDataset *ds, int row)
{
	return ds->x + (size_t)row * (size_t)ds->n_vars;
}

/* Reads one line of any length; caller frees. Returns NULL at end of file. */
static char *
read_line(FILE *fp)
{
	size_t cap = 128;
	size_t len = 0;
	char *buf = malloc(cap);
	int c;

	if (buf == NULL)
		return NULL;

	for (;;) {
		c = fgetc(fp);
		if (c == EOF) {
			if (len == 0) {
				free(buf);
				return NULL;
			}
			break;
		}
		if (c == '\n')
			break;
		if (len + 2 > cap) {
			char *grown;

			cap *= 2;
			grown = realloc(buf, cap);
			if (grown == NULL) {
				free(buf);
				return NULL;
			}
			buf = grown;
		}
		buf[len++] = (char)c;
	}

	buf[len] = '\0';
	return buf;
}

/*
 * Splits a line into fields. Returns the field count, or -1 when the line
 * carries no data (blank or comment only).
 */
static int
tokenize(char *line, char *fields[], int max_fields)
{
	char *hash = strchr(line, '#');
	char *p = line;
	int count = 0;

	if (hash != NULL)
		*hash = '\0';

	while (*p != '\0' && count < max_fields) {
		while (*p != '\0' && (isspace((unsigned char)*p) || *p == ',' || *p == ';'))
			p++;
		if (*p == '\0')
			break;

		fields[count++] = p;
		while (*p != '\0' && !isspace((unsigned char)*p) && *p != ',' && *p != ';')
			p++;
		if (*p != '\0')
			*p++ = '\0';
	}

	return count == 0 ? -1 : count;
}

static int
parse_double(const char *text, double *out)
{
	char *end = NULL;
	double value;

	value = strtod(text, &end);
	if (end == text || *end != '\0')
		return 0;
	*out = value;
	return 1;
}

/*
 * A header is a row in which no field is a number.  Requiring *all* fields
 * to be non-numeric keeps a typo in an otherwise numeric row (`1 oops`)
 * from being silently swallowed as column names.
 */
static int
row_is_header(char *const *fields, int count)
{
	double scratch;
	int i;

	for (i = 0; i < count; i++) {
		if (parse_double(fields[i], &scratch))
			return 0;
	}
	return 1;
}

static char *
dup_string(const char *text)
{
	size_t n = strlen(text) + 1;
	char *copy = malloc(n);

	if (copy != NULL)
		memcpy(copy, text, n);
	return copy;
}

static void
assign_default_names(GpDataset *ds)
{
	char scratch[32];
	int i;

	for (i = 0; i < ds->n_vars; i++) {
		if (ds->var_names[i] != NULL)
			continue;
		snprintf(scratch, sizeof(scratch), "x%d", i);
		ds->var_names[i] = dup_string(scratch);
	}
	if (ds->target_name == NULL)
		ds->target_name = dup_string("y");
}

int
gp_dataset_load(GpDataset *ds, const char *path, char *err, size_t errlen)
{
	FILE *fp;
	char *line;
	char *fields[GP_MAX_COLUMNS];
	int line_no = 0;
	int capacity = 0;
	int header_seen = 0;

	gp_dataset_init(ds);

	fp = fopen(path, "r");
	if (fp == NULL) {
		snprintf(err, errlen, "cannot open '%s'", path);
		return -1;
	}

	while ((line = read_line(fp)) != NULL) {
		int count;
		int i;

		line_no++;
		count = tokenize(line, fields, GP_MAX_COLUMNS);
		if (count < 0) {
			free(line);
			continue;
		}

		if (count < 2) {
			snprintf(err, errlen,
			         "%s:%d: expected at least 2 columns (inputs then target), found %d",
			         path, line_no, count);
			free(line);
			goto fail;
		}

		/* A leading non-numeric row is a header giving the column names. */
		if (ds->n_vars == 0 && !header_seen && row_is_header(fields, count)) {
			header_seen = 1;
			ds->n_vars = count - 1;
			ds->var_names = calloc((size_t)ds->n_vars, sizeof(*ds->var_names));
			if (ds->var_names == NULL) {
				snprintf(err, errlen, "out of memory");
				free(line);
				goto fail;
			}
			for (i = 0; i < ds->n_vars; i++)
				ds->var_names[i] = dup_string(fields[i]);
			ds->target_name = dup_string(fields[count - 1]);
			free(line);
			continue;
		}

		if (ds->n_vars == 0) {
			ds->n_vars = count - 1;
			ds->var_names = calloc((size_t)ds->n_vars, sizeof(*ds->var_names));
			if (ds->var_names == NULL) {
				snprintf(err, errlen, "out of memory");
				free(line);
				goto fail;
			}
		} else if (count - 1 != ds->n_vars) {
			snprintf(err, errlen,
			         "%s:%d: row has %d columns but %d were expected",
			         path, line_no, count, ds->n_vars + 1);
			free(line);
			goto fail;
		}

		if (ds->n_rows == capacity) {
			int grown_cap = capacity == 0 ? 64 : capacity * 2;
			double *nx = realloc(ds->x,
			                     (size_t)grown_cap * (size_t)ds->n_vars * sizeof(*ds->x));
			double *ny = realloc(ds->y, (size_t)grown_cap * sizeof(*ds->y));

			if (nx != NULL)
				ds->x = nx;
			if (ny != NULL)
				ds->y = ny;
			if (nx == NULL || ny == NULL) {
				snprintf(err, errlen, "out of memory");
				free(line);
				goto fail;
			}
			capacity = grown_cap;
		}

		for (i = 0; i < count; i++) {
			double value;

			if (!parse_double(fields[i], &value)) {
				snprintf(err, errlen, "%s:%d: '%s' is not a number",
				         path, line_no, fields[i]);
				free(line);
				goto fail;
			}
			if (i == count - 1)
				ds->y[ds->n_rows] = value;
			else
				ds->x[(size_t)ds->n_rows * (size_t)ds->n_vars + (size_t)i] = value;
		}

		ds->n_rows++;
		free(line);
	}

	fclose(fp);
	fp = NULL;

	if (ds->n_rows == 0) {
		snprintf(err, errlen, "%s contains no data rows", path);
		goto fail;
	}

	assign_default_names(ds);
	return 0;

fail:
	if (fp != NULL)
		fclose(fp);
	gp_dataset_free(ds);
	return -1;
}

static int
alloc_rows(GpDataset *ds, int n_rows, int n_vars)
{
	ds->n_rows = n_rows;
	ds->n_vars = n_vars;
	ds->x = calloc((size_t)(n_rows > 0 ? n_rows : 1) * (size_t)n_vars, sizeof(*ds->x));
	ds->y = calloc((size_t)(n_rows > 0 ? n_rows : 1), sizeof(*ds->y));
	return (ds->x != NULL && ds->y != NULL) ? 0 : -1;
}

static int
copy_names(GpDataset *dst, const GpDataset *src)
{
	int i;

	dst->var_names = calloc((size_t)src->n_vars, sizeof(*dst->var_names));
	if (dst->var_names == NULL)
		return -1;
	for (i = 0; i < src->n_vars; i++)
		dst->var_names[i] = dup_string(src->var_names[i]);
	dst->target_name = dup_string(src->target_name);
	return 0;
}

int
gp_dataset_split(const GpDataset *src, double train_frac, GpRng *rng,
                 GpDataset *train, GpDataset *test)
{
	int *order;
	int n_train;
	int i;

	gp_dataset_init(train);
	gp_dataset_init(test);

	n_train = (int)((double)src->n_rows * train_frac + 0.5);
	if (train_frac >= 1.0 || n_train >= src->n_rows)
		n_train = src->n_rows;
	if (n_train < 1)
		n_train = 1;

	order = malloc((size_t)src->n_rows * sizeof(*order));
	if (order == NULL)
		return -1;
	for (i = 0; i < src->n_rows; i++)
		order[i] = i;

	if (n_train < src->n_rows) {
		/* Fisher-Yates, so the split is not correlated with row order. */
		for (i = src->n_rows - 1; i > 0; i--) {
			int j = (int)gp_rng_below(rng, (uint32_t)(i + 1));
			int tmp = order[i];

			order[i] = order[j];
			order[j] = tmp;
		}
	}

	if (alloc_rows(train, n_train, src->n_vars) != 0 ||
	    alloc_rows(test, src->n_rows - n_train, src->n_vars) != 0 ||
	    copy_names(train, src) != 0 || copy_names(test, src) != 0) {
		free(order);
		gp_dataset_free(train);
		gp_dataset_free(test);
		return -1;
	}

	for (i = 0; i < src->n_rows; i++) {
		GpDataset *dst = i < n_train ? train : test;
		int dst_row = i < n_train ? i : i - n_train;
		int row = order[i];

		memcpy(dst->x + (size_t)dst_row * (size_t)src->n_vars,
		       gp_dataset_row(src, row),
		       (size_t)src->n_vars * sizeof(*src->x));
		dst->y[dst_row] = src->y[row];
	}

	free(order);
	return 0;
}
