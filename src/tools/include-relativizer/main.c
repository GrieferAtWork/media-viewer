/* ---------------------------------------------------------------------------
 * include-relativizer

 * Rewrites every `#include <path>` / `#include "path"` directive whose target
 * exists under one of the given include directories, so the directive resolves
 * relative to the file that contains it: `#include "rel/path.h"`.

 * Nothing is project-specific: the tool only receives the include directories
 * to search and the files to scan.

 * Usage:
 *     include-relativizer.exe [-I<include-dir>]... [-f<file>]... [--dry-run] [--verbose]

 * Files may also be given as bare positional arguments. Paths are compared as
 * text (separators unified to '/', "." and ".." resolved); no filesystem
 * canonicalization is performed.
 * --------------------------------------------------------------------------- */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Buf {
    char *data; /* [1..1] [owned] bytes, NUL-terminated once finalize() runs */
    size_t len; /* [0..cap] */
    size_t cap; /* [1..1] */
} Buf;

static void die(const char *message) {
    fprintf(stderr, "[error] %s\n", message);
    exit(1);
}

static void buf_append(Buf *b, const char *s, size_t n) {
    if (n == 0) return;
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->len + n) cap *= 2;
        char *data = realloc(b->data, cap);
        if (!data) die("out of memory");
        b->data = data;
        b->cap = cap;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
}

/* Terminates the buffer so it can be used as a C string. */
static void buf_final(Buf *b) {
    const char nul = '\0';
    buf_append(b, &nul, 1);
}

static void add(char ***list, size_t *count, const char *value) {
    char **grown = realloc(*list, (*count + 1) * sizeof *grown);
    if (!grown) die("out of memory");
    *list = grown;
    (*list)[*count] = malloc(strlen(value) + 1);
    if (!(*list)[*count]) die("out of memory");
    strcpy((*list)[*count], value);
    (*count)++;
}

static int is_sep(char c) { return c == '/' || c == '\\'; }

/* Copy `path` to `out` with '/' separators, doubled separators collapsed and
 * "." / ".." segments resolved. */
static void normalize(const char *path, Buf *out) {
    size_t i = 0;
    if (is_sep(path[0])) buf_append(out, "/", 1);
    while (path[i]) {
        while (is_sep(path[i])) i++;
        if (!path[i]) break;
        size_t start = i;
        while (path[i] && !is_sep(path[i])) i++;
        size_t len = i - start;
        if (len == 1 && path[start] == '.') continue;
        if (len == 2 && path[start] == '.' && path[start + 1] == '.') {
            size_t n = out->len;
            if (n > 0) {
                size_t j = n - 1;
                while (j > 0 && out->data[j - 1] != '/') j--;
                out->len = (j > 0) ? j - 1 : 0;
            }
            continue;
        }
        if (out->len > 0 && out->data[out->len - 1] != '/') buf_append(out, "/", 1);
        buf_append(out, path + start, len);
    }
    buf_final(out);
}

/* Length of the longest directory prefix shared by two normalized paths. */
static size_t common_dir(const char *a, const char *b) {
    size_t i = 0, sep = 0;
    while (a[i] && b[i] && a[i] == b[i]) {
        if (a[i] == '/') sep = i + 1;
        i++;
    }
    return sep;
}

/* Path from the directory of `file` to `target`, both normalized. */
static char *relative_path(const char *file, const char *target) {
    size_t common = common_dir(file, target);
    size_t up = 0;
    for (const char *p = file + common; *p; p++) {
        if (*p == '/') up++;
    }
    Buf out = {0, 0, 0};
    for (size_t i = 0; i < up; i++) buf_append(&out, "../", 3);
    buf_append(&out, target + common, strlen(target + common));
    buf_final(&out);
    if (!out.data) die("out of memory");
    return out.data;
}

/* `token` is a plain relative include path when it carries no drive letter and
 * no leading separator. */
static int is_relative_token(const char *token) {
    if (!token[0] || is_sep(token[0])) return 0;
    for (const char *p = token; *p; p++) {
        if (*p == ':') return 0;
    }
    return 1;
}

/* Rewrites `path` in place. Returns the number of rewritten directives, or -1
 * on failure. */
static int process_file(const char *path, const char **dirs, size_t dir_count,
                        int dry_run, int verbose) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "[error] cannot read %s\n", path);
        return -1;
    }
    Buf src = {0, 0, 0};
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) buf_append(&src, chunk, n);
    fclose(f);

    Buf file = {0, 0, 0};
    normalize(path, &file);

    Buf out = {0, 0, 0};
    size_t rewrote = 0;
    size_t i = 0;

    while (i < src.len) {
        int consumed = 0;
        if (src.data[i] == '#' && (i == 0 || isspace((unsigned char)src.data[i - 1]))) {
            size_t j = i + 1;
            while (j < src.len && (src.data[j] == ' ' || src.data[j] == '\t')) j++;
            if (j + 7 <= src.len && memcmp(src.data + j, "include", 7) == 0) {
                size_t k = j + 7;
                while (k < src.len && (src.data[k] == ' ' || src.data[k] == '\t')) k++;
                if (k < src.len && (src.data[k] == '<' || src.data[k] == '"')) {
                    char close = (src.data[k] == '<') ? '>' : '"';
                    size_t end = k + 1;
                    while (end < src.len && src.data[end] != close &&
                           src.data[end] != '\n' && src.data[end] != '\r') {
                        end++;
                    }
                    if (end < src.len && src.data[end] == close) {
                        size_t token_len = end - k - 1;
                        char *token = malloc(token_len + 1);
                        if (!token) die("out of memory");
                        memcpy(token, src.data + k + 1, token_len);
                        token[token_len] = '\0';
                        if (is_relative_token(token)) {
                            for (size_t d = 0; d < dir_count; d++) {
                                Buf raw = {0, 0, 0};
                                Buf dir = {0, 0, 0};
                                normalize(dirs[d], &dir);
                                /* dir.data is NUL-terminated: append the text only. */
                                buf_append(&raw, dir.data, dir.len - 1);
                                buf_append(&raw, "/", 1);
                                buf_append(&raw, token, token_len);
                                buf_final(&raw);
                                free(dir.data);

                                Buf target = {0, 0, 0};
                                normalize(raw.data, &target);
                                free(raw.data);

                                FILE *found = fopen(target.data, "rb");
                                if (!found) {
                                    free(target.data);
                                    continue;
                                }
                                fclose(found);

                                if (strcmp(target.data, file.data) != 0) {
                                    char *rel = relative_path(file.data, target.data);
                                    /* An angle-bracket include needs the quoted
                                     * form even when the path text is unchanged. */
                                    if (strcmp(rel, token) != 0 || src.data[k] == '<') {
                                        if (verbose) {
                                            printf("  %s: %s -> \"%s\"\n", path, token, rel);
                                        }
                                        buf_append(&out, src.data + i, k - i);  /* "#include " */
                                        buf_append(&out, "\"", 1);
                                        buf_append(&out, rel, strlen(rel));
                                        buf_append(&out, "\"", 1);
                                        rewrote++;
                                        i = end + 1;  /* the closing > / " is emitted above */
                                        consumed = 1;
                                    }
                                    free(rel);
                                }
                                free(target.data);
                                break;
                            }
                        }
                        free(token);
                    }
                }
            }
        }
        if (!consumed) {
            buf_append(&out, src.data + i, 1);
            i++;
        }
    }

    if (rewrote == 0) {
        free(src.data);
        free(out.data);
        free(file.data);
        return 0;
    }

    if (dry_run) {
        printf("[dry-run] %s: %d directive(s)\n", path, (int)rewrote);
        return (int)rewrote;
    }

    char *tmp = malloc(strlen(path) + 5);
    if (!tmp) die("out of memory");
    strcpy(tmp, path);
    strcat(tmp, ".tmp");

    FILE *w = fopen(tmp, "wb");
    if (!w) {
        fprintf(stderr, "[error] cannot write %s\n", tmp);
        free(tmp);
        free(src.data);
        free(out.data);
        free(file.data);
        return -1;
    }
    size_t written = fwrite(out.data, 1, out.len, w);
    fclose(w);
    if (written != out.len || remove(path) != 0 || rename(tmp, path) != 0) {
        fprintf(stderr, "[error] cannot replace %s\n", path);
        free(tmp);
        free(src.data);
        free(out.data);
        free(file.data);
        return -1;
    }
    free(tmp);
    free(src.data);
    free(out.data);
    free(file.data);
    return (int)rewrote;
}

static void usage(const char *argv0) {
    fprintf(stderr,
            "usage: %s [-I<include-dir>]... [-f<file>]... [--dry-run] [--verbose]\n",
            argv0);
}

int main(int argc, char **argv) {
    char **dirs = NULL, **files = NULL;
    size_t dir_count = 0, file_count = 0;
    int dry_run = 0, verbose = 0;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] == '-' && a[1] == 'I' && a[2]) {
            add(&dirs, &dir_count, a + 2);
        } else if (a[0] == '-' && a[1] == 'f' && a[2]) {
            add(&files, &file_count, a + 2);
        } else if (strcmp(a, "--dry-run") == 0) {
            dry_run = 1;
        } else if (strcmp(a, "--verbose") == 0) {
            verbose = 1;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(a, "--") == 0) {
            continue;
        } else if (a[0] == '-') {
            fprintf(stderr, "[error] unknown option %s\n", a);
            usage(argv[0]);
            return 1;
        } else {
            add(&files, &file_count, a);
        }
    }

    if (dir_count == 0 || file_count == 0) {
        usage(argv[0]);
        return 1;
    }

    size_t total = 0, touched = 0;
    int failed = 0;
    for (size_t i = 0; i < file_count; i++) {
        int n = process_file(files[i], dirs, dir_count, dry_run, verbose);
        if (n < 0) {
            failed = 1;
        } else if (n > 0) {
            total += (size_t)n;
            touched++;
            if (!verbose) printf("[relativize] %s: %d\n", files[i], n);
        }
    }

    printf("[ok] %d include directive(s) rewritten in %d file(s)\n",
           (int)total, (int)touched);
    return failed ? 1 : 0;
}
