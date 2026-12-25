#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "config.h"
#include "util.h"

/* The hash search uses unaligned, little-endian loads. */
#if defined(__x86_64__) || defined(__i386__)
#define AG_HAVE_HASH_SEARCH 1
#if defined(__clang__) || __GNUC__ >= 5
#include <immintrin.h>
#define AG_HAVE_AVX2_TARGET 1
#endif
#endif

#ifdef _WIN32
#include <windows.h>
#define flockfile(x)
#define funlockfile(x)
#define getc_unlocked(x) getc(x)
#endif

#define CHECK_AND_RETURN(ptr)             \
    if (ptr == NULL) {                    \
        die("Memory allocation failed."); \
    }                                     \
    return ptr;

FILE *out_fd = NULL;
ag_stats stats;
void *ag_malloc(size_t size) {
    void *ptr = malloc(size);
    CHECK_AND_RETURN(ptr)
}

void *ag_realloc(void *ptr, size_t size) {
    void *new_ptr = realloc(ptr, size);
    CHECK_AND_RETURN(new_ptr)
}

void *ag_calloc(size_t count, size_t size) {
    void *ptr = calloc(count, size);
    CHECK_AND_RETURN(ptr)
}

char *ag_strdup(const char *s) {
    char *str = strdup(s);
    CHECK_AND_RETURN(str)
}

char *ag_strndup(const char *s, size_t size) {
    char *str = NULL;
#ifdef HAVE_STRNDUP
    str = strndup(s, size);
    CHECK_AND_RETURN(str)
#else
    str = (char *)ag_malloc(size + 1);
    strlcpy(str, s, size + 1);
    return str;
#endif
}

void free_strings(char **strs, const size_t strs_len) {
    if (strs == NULL) {
        return;
    }
    size_t i;
    for (i = 0; i < strs_len; i++) {
        free(strs[i]);
    }
    free(strs);
}

static void generate_alpha_skip(const char *find, size_t f_len, size_t skip_lookup[], const int case_sensitive) {
    size_t i;

    for (i = 0; i < 256; i++) {
        skip_lookup[i] = f_len;
    }

    f_len--;

    for (i = 0; i < f_len; i++) {
        unsigned char c = find[i];
        if (case_sensitive) {
            skip_lookup[c] = f_len - i;
        } else {
            skip_lookup[tolower(c)] = f_len - i;
            skip_lookup[toupper(c)] = f_len - i;
        }
    }
}

static int is_prefix(const char *s, const size_t s_len, const size_t pos, const int case_sensitive) {
    size_t i;

    for (i = 0; pos + i < s_len; i++) {
        if (case_sensitive) {
            if (s[i] != s[i + pos]) {
                return 0;
            }
        } else {
            if (tolower((unsigned char)s[i]) != tolower((unsigned char)s[i + pos])) {
                return 0;
            }
        }
    }

    return 1;
}

static size_t suffix_len(const char *s, const size_t s_len, const size_t pos, const int case_sensitive) {
    size_t i;

    for (i = 0; i < pos; i++) {
        if (case_sensitive) {
            if (s[pos - i] != s[s_len - i - 1]) {
                break;
            }
        } else {
            if (tolower((unsigned char)s[pos - i]) != tolower((unsigned char)s[s_len - i - 1])) {
                break;
            }
        }
    }

    return i;
}

static void generate_find_skip(const char *find, const size_t f_len, size_t **skip_lookup, const int case_sensitive) {
    size_t i;
    size_t s_len;
    size_t *sl = ag_malloc(f_len * sizeof(size_t));
    *skip_lookup = sl;
    size_t last_prefix = f_len;

    for (i = last_prefix; i > 0; i--) {
        if (is_prefix(find, f_len, i, case_sensitive)) {
            last_prefix = i;
        }
        sl[i - 1] = last_prefix + (f_len - i);
    }

    for (i = 0; i < f_len; i++) {
        s_len = suffix_len(find, f_len, i, case_sensitive);
        if (find[i - s_len] != find[f_len - 1 - s_len]) {
            sl[f_len - 1 - s_len] = f_len - 1 - i + s_len;
        }
    }
}

size_t ag_max(size_t a, size_t b) {
    if (b > a) {
        return b;
    }
    return a;
}

size_t ag_min(size_t a, size_t b) {
    if (b < a) {
        return b;
    }
    return a;
}

#ifdef AG_HAVE_HASH_SEARCH
static void generate_hash(const char *find, const size_t f_len, uint8_t *h_table, const int case_sensitive) {
    int i;
    for (i = f_len - sizeof(uint16_t); i >= 0; i--) {
        // Add all 2^sizeof(uint16_t) combinations of capital letters to the hash table
        int caps_set;
        for (caps_set = 0; caps_set < (1 << sizeof(uint16_t)); caps_set++) {
            word_t word;
            memcpy(&word.as_chars, find + i, sizeof(uint16_t));
            int cap_index;
            // Capitalize the letters whose corresponding bits in caps_set are 1
            for (cap_index = 0; cap_index < (int)sizeof(word.as_chars); cap_index++) {
                if ((caps_set >> cap_index) & 1)
                    word.as_chars[cap_index] -= 'a' - 'A';
            }
            size_t h;
            // Find next free cell
            for (h = word.as_word % H_SIZE; h_table[h]; h = (h + 1) % H_SIZE)
                ;
            h_table[h] = i + 1;
            // Don't add capital letters if case sensitive
            if (case_sensitive)
                break;
        }
    }
}
#endif

static int literal_byte_matches(unsigned char c, unsigned char query, int case_sensitive) {
    return (case_sensitive ? c : tolower(c)) == query;
}

/* Boyer-Moore strstr */
static const char *boyer_moore_strnstr(const char *s, const char *find, const size_t s_len, const size_t f_len,
                                       const size_t alpha_skip_lookup[], const size_t *find_skip, const int case_sensitive) {
    ssize_t i;
    size_t pos = f_len - 1;

    while (pos < s_len) {
        for (i = f_len - 1; literal_byte_matches(s[pos], find[i], case_sensitive); pos--, i--) {
            if (i == 0) {
                return s + pos;
            }
        }
        pos += ag_max(alpha_skip_lookup[(unsigned char)s[pos]], find_skip[i]);
    }

    return NULL;
}

#ifdef AG_HAVE_AVX2_TARGET
static int ascii_literal(const char *find, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        if ((unsigned char)find[i] >= 128) {
            return 0;
        }
    }
    return 1;
}

/* Test 32 possible starts at once. The query has already been lowercased for insensitive searches. */
__attribute__((target("avx2"))) static const char *avx2_strnstr(const char *s, const char *find, size_t s_len, size_t f_len, int case_sensitive) {
    size_t last = f_len - 1;
    const __m256i first_byte = _mm256_set1_epi8(find[0]);
    const __m256i last_byte = _mm256_set1_epi8(find[last]);
    const __m256i first_mask = _mm256_set1_epi8(!case_sensitive && find[0] >= 'a' && find[0] <= 'z' ? 0x20 : 0);
    const __m256i last_mask = _mm256_set1_epi8(!case_sensitive && find[last] >= 'a' && find[last] <= 'z' ? 0x20 : 0);
    /* Overlap the last block if needed, keeping both loads within the file. */
    const char *final_block = s + (s_len - last - 32);
    for (;;) {
        __m256i first, end;
        memcpy(&first, s, sizeof(first));
        memcpy(&end, s + last, sizeof(end));
        first = _mm256_cmpeq_epi8(_mm256_or_si256(first, first_mask), first_byte);
        end = _mm256_cmpeq_epi8(_mm256_or_si256(end, last_mask), last_byte);
        unsigned int candidates = (unsigned int)_mm256_movemask_epi8(_mm256_and_si256(first, end));
        while (candidates) {
            const char *candidate = s + __builtin_ctz(candidates);
            if (case_sensitive) {
                if (memcmp(candidate, find, f_len) == 0) {
                    return candidate;
                }
            } else {
                size_t i;
                for (i = 1; i < last && tolower((unsigned char)candidate[i]) == (unsigned char)find[i]; i++) {
                }
                if (i == last) {
                    return candidate;
                }
            }
            candidates &= candidates - 1;
        }
        if (s == final_block) {
            return NULL;
        }
        s = final_block - s < 32 ? final_block : s + 32;
    }
}
#endif

#ifdef AG_HAVE_HASH_SEARCH
// Clang's -fsanitize=alignment (included in -fsanitize=undefined) will flag
// the intentional unaligned access here, so suppress it for this function
static NO_SANITIZE_ALIGNMENT const char *hash_strnstr(const char *s, const char *find, const size_t s_len, const size_t f_len, uint8_t *h_table, const int case_sensitive) {
    // Step through s
    const size_t step = f_len - sizeof(uint16_t) + 1;
    size_t s_i = f_len - sizeof(uint16_t);
    for (; s_i <= s_len - f_len; s_i += step) {
        size_t h;
        for (h = *(const uint16_t *)(s + s_i) % H_SIZE; h_table[h]; h = (h + 1) % H_SIZE) {
            const char *R = s + s_i - (h_table[h] - 1);
            size_t i;
            // Check putative match
            for (i = 0; i < f_len; i++) {
                if (!literal_byte_matches(R[i], find[i], case_sensitive))
                    goto next_hash_cell;
            }
            return R; // Found
        next_hash_cell:;
        }
    }
    // Check tail
    for (s_i = s_i - step + 1; s_i <= s_len - f_len; s_i++) {
        size_t i;
        const char *R = s + s_i;
        for (i = 0; i < f_len; i++) {
            if (!literal_byte_matches(R[i], find[i], case_sensitive))
                goto next_start;
        }
        return R;
    next_start:;
    }
    return NULL;
}
#endif

static size_t alpha_skip[256];
size_t *find_skip_lookup;
#ifdef AG_HAVE_HASH_SEARCH
static uint8_t hash_table[H_SIZE] __attribute__((aligned(64)));
#endif
#ifdef AG_HAVE_AVX2_TARGET
static int use_avx2;
#endif
static enum { LITERAL_BOYER_MOORE,
              LITERAL_HASH,
              LITERAL_MEMMEM } literal_fallback;

void init_literal_search(void) {
    const size_t len = opts.query_len;
    const int case_sensitive = opts.casing == CASE_SENSITIVE;

    literal_fallback = LITERAL_BOYER_MOORE;
    if (len >= 2 * sizeof(uint16_t) - 1 && len < UCHAR_MAX) {
#ifdef AG_HAVE_AVX2_TARGET
        use_avx2 = len <= 32 && __builtin_cpu_supports("avx2") &&
                   (case_sensitive || ascii_literal(opts.query, len));
#endif
#ifdef AG_HAVE_HASH_SEARCH
        literal_fallback = LITERAL_HASH;
#endif
#ifdef HAVE_MEMMEM
        if (case_sensitive) {
            literal_fallback = LITERAL_MEMMEM;
        }
#endif
    }

#ifdef AG_HAVE_HASH_SEARCH
    if (literal_fallback == LITERAL_HASH) {
        generate_hash(opts.query, len, hash_table, case_sensitive);
    }
#endif
    if (literal_fallback == LITERAL_BOYER_MOORE) {
        generate_alpha_skip(opts.query, len, alpha_skip, case_sensitive);
    }
    /* Whole-word searches also use this table to skip rejected matches. */
    if (literal_fallback == LITERAL_BOYER_MOORE || opts.word_regexp) {
        generate_find_skip(opts.query, len, &find_skip_lookup, case_sensitive);
    }
}

const char *literal_strnstr(const char *s, size_t s_len) {
    const size_t len = opts.query_len;
    if (s_len < len) {
        return NULL;
    }
#ifdef AG_HAVE_AVX2_TARGET
    /* A vector needs 32 possible starting positions in the remaining buffer. */
    if (use_avx2 && s_len - len >= 31) {
        return avx2_strnstr(s, opts.query, s_len, len, opts.casing == CASE_SENSITIVE);
    }
#endif
#ifdef HAVE_MEMMEM
    if (literal_fallback == LITERAL_MEMMEM) {
        return memmem(s, s_len, opts.query, len);
    }
#endif
#ifdef AG_HAVE_HASH_SEARCH
    if (literal_fallback == LITERAL_HASH) {
        return hash_strnstr(s, opts.query, s_len, len, hash_table, opts.casing == CASE_SENSITIVE);
    }
#endif
    return boyer_moore_strnstr(s, opts.query, s_len, len, alpha_skip, find_skip_lookup, opts.casing == CASE_SENSITIVE);
}

size_t invert_matches(const char *buf, const size_t buf_len, match_t matches[], size_t matches_len) {
    size_t i;
    size_t match_read_index = 0;
    size_t inverted_match_count = 0;
    size_t inverted_match_start = 0;
    size_t last_line_end = 0;
    int in_inverted_match = TRUE;
    match_t next_match;

    log_debug("Inverting %u matches.", matches_len);

    if (matches_len > 0) {
        next_match = matches[0];
    } else {
        next_match.start = buf_len + 1;
    }

    /* No matches, so the whole buffer is now a match. */
    if (matches_len == 0) {
        matches[0].start = 0;
        matches[0].end = buf_len - 1;
        return 1;
    }

    for (i = 0; i < buf_len; i++) {
        if (i == next_match.start) {
            i = next_match.end - 1;

            match_read_index++;

            if (match_read_index < matches_len) {
                next_match = matches[match_read_index];
            }

            if (in_inverted_match && last_line_end > inverted_match_start) {
                matches[inverted_match_count].start = inverted_match_start;
                matches[inverted_match_count].end = last_line_end - 1;

                inverted_match_count++;
            }

            in_inverted_match = FALSE;
        } else if (i == buf_len - 1 && in_inverted_match) {
            matches[inverted_match_count].start = inverted_match_start;
            matches[inverted_match_count].end = i;

            inverted_match_count++;
        } else if (buf[i] == '\n') {
            last_line_end = i + 1;

            if (!in_inverted_match) {
                inverted_match_start = last_line_end;
            }

            in_inverted_match = TRUE;
        }
    }

    for (i = 0; i < matches_len; i++) {
        log_debug("Inverted match %i start %i end %i.", i, matches[i].start, matches[i].end);
    }

    return inverted_match_count;
}

void realloc_matches(match_t **matches, size_t *matches_size, size_t matches_len) {
    if (matches_len < *matches_size) {
        return;
    }
    /* TODO: benchmark initial size of matches. 100 may be too small/big */
    *matches_size = *matches ? *matches_size * 2 : 100;
    *matches = ag_realloc(*matches, *matches_size * sizeof(match_t));
}

pcre2_code *compile_regex(const char *pattern, uint32_t flags) {
    PCRE2_SIZE error_offset;
    int error_code;
    pcre2_code *regex = pcre2_compile((PCRE2_SPTR)pattern, PCRE2_ZERO_TERMINATED, flags, &error_code, &error_offset, NULL);
    if (regex == NULL) {
        PCRE2_UCHAR error_message[256];
        int rc = pcre2_get_error_message(error_code, error_message, sizeof(error_message));
        die("Bad regex! pcre2_compile() failed at position %zu: %s\nIf you meant to search for a literal string, run ag with -Q",
            error_offset,
            rc >= 0 ? (const char *)error_message : "unknown PCRE2 error");
    }

    uint32_t has_jit = 0;
    pcre2_config(PCRE2_CONFIG_JIT, &has_jit);
    if (has_jit) {
        int jit_rc = pcre2_jit_compile(regex, PCRE2_JIT_COMPLETE);
        if (jit_rc != 0) {
            log_debug("pcre2_jit_compile() failed: %d. Falling back to non-JIT.", jit_rc);
        }
    }
    return regex;
}

void log_regex_match_error(int error_code, const char *path) {
    PCRE2_UCHAR error_message[256];
    int rc = pcre2_get_error_message(error_code, error_message, sizeof(error_message));
    log_err("%s: pcre2_match() failed (%d): %s", path[0] ? path : "stdin", error_code,
            rc >= 0 ? (const char *)error_message : "unknown PCRE2 error");
}

/* Path filters and content searches run sequentially within a worker. */
static __thread pcre2_match_data *worker_match_data;

pcre2_match_data *get_match_data(void) {
    if (!worker_match_data) {
        worker_match_data = pcre2_match_data_create(1, NULL);
    }
    return worker_match_data;
}

void free_match_data(void) {
    pcre2_match_data_free(worker_match_data);
    worker_match_data = NULL;
}

int regex_matches(const pcre2_code *regex, const char *subject) {
    pcre2_match_data *match_data = get_match_data();
    if (match_data == NULL) {
        log_regex_match_error(PCRE2_ERROR_NOMEMORY, subject);
        return 0;
    }

    int rc = pcre2_match(regex, (PCRE2_SPTR)subject, strlen(subject), 0, 0, match_data, NULL);
    if (rc < 0 && rc != PCRE2_ERROR_NOMATCH) {
        log_regex_match_error(rc, subject);
    }
    return rc >= 0;
}

/* This function is very hot. It's called on every file. */
int is_binary(const void *buf, const size_t buf_len) {
    size_t suspicious_bytes = 0;
    size_t total_bytes = buf_len > 512 ? 512 : buf_len;
    const unsigned char *buf_c = buf;
    size_t i;

    if (buf_len == 0) {
        /* Is an empty file binary? Is it text? */
        return 0;
    }

    if (buf_len >= 3 && buf_c[0] == 0xEF && buf_c[1] == 0xBB && buf_c[2] == 0xBF) {
        /* UTF-8 BOM. This isn't binary. */
        return 0;
    }

    if (buf_len >= 5 && strncmp(buf, "%PDF-", 5) == 0) {
        /* PDF. This is binary. */
        return 1;
    }

    for (i = 0; i < total_bytes; i++) {
        if (buf_c[i] == '\0') {
            /* NULL char. It's binary */
            return 1;
        } else if ((buf_c[i] < 7 || buf_c[i] > 14) && (buf_c[i] < 32 || buf_c[i] > 127)) {
            /* UTF-8 detection */
            if (buf_c[i] > 193 && buf_c[i] < 224 && i + 1 < total_bytes) {
                i++;
                if (buf_c[i] > 127 && buf_c[i] < 192) {
                    continue;
                }
            } else if (buf_c[i] > 223 && buf_c[i] < 240 && i + 2 < total_bytes) {
                i++;
                if (buf_c[i] > 127 && buf_c[i] < 192 && buf_c[i + 1] > 127 && buf_c[i + 1] < 192) {
                    i++;
                    continue;
                }
            }
            suspicious_bytes++;
            /* Disk IO is so slow that it's worthwhile to do this calculation after every suspicious byte. */
            /* This is true even on a 1.6Ghz Atom with an Intel 320 SSD. */
            /* Read at least 32 bytes before making a decision */
            if (i >= 32 && (suspicious_bytes * 100) / total_bytes > 10) {
                return 1;
            }
        }
    }
    if ((suspicious_bytes * 100) / total_bytes > 10) {
        return 1;
    }

    return 0;
}

int is_regex(const char *query) {
    char regex_chars[] = {
        '$',
        '(',
        ')',
        '*',
        '+',
        '.',
        '?',
        '[',
        '\\',
        '^',
        '{',
        '|',
        '\0'
    };

    return (strpbrk(query, regex_chars) != NULL);
}

int is_fnmatch(const char *filename) {
    char fnmatch_chars[] = {
        '!',
        '*',
        '?',
        '[',
        ']',
        '\0'
    };

    return (strpbrk(filename, fnmatch_chars) != NULL);
}

int binary_search(const char *needle, char **haystack, int start, int end) {
    int mid;
    int rc;

    if (start == end) {
        return -1;
    }

    mid = start + ((end - start) / 2);

    rc = strcmp(needle, haystack[mid]);
    if (rc < 0) {
        return binary_search(needle, haystack, start, mid);
    } else if (rc > 0) {
        return binary_search(needle, haystack, mid + 1, end);
    }

    return mid;
}

static int wordchar_table[256];

void init_wordchar_table(void) {
    int i;
    for (i = 0; i < 256; ++i) {
        char ch = (char)i;
        wordchar_table[i] =
            ('a' <= ch && ch <= 'z') ||
            ('A' <= ch && ch <= 'Z') ||
            ('0' <= ch && ch <= '9') ||
            ch == '_';
    }
}

int is_wordchar(char ch) {
    return wordchar_table[(unsigned char)ch];
}

int is_lowercase(const char *s) {
    int i;
    for (i = 0; s[i] != '\0'; i++) {
        unsigned char c = s[i];
        if (!isascii(c) || isupper(c)) {
            return FALSE;
        }
    }
    return TRUE;
}

int classify_path(const char *path, const struct dirent *d, int need_dev, ag_file_class_t *out) {
    out->is_symlink = FALSE;
    out->is_named_pipe = FALSE;
    out->is_dir = FALSE;
    out->dev = AG_NODEV;

#ifdef _WIN32
    char *full_path;
    ag_asprintf(&full_path, "%s\\%s", path, d->d_name);
    DWORD attrs = GetFileAttributesA(full_path);
    free(full_path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return -1;
    }
    out->is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->is_symlink = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    return 0;
#else
#ifdef HAVE_DIRENT_DTYPE
    /* Some filesystems, e.g. ReiserFS, always return a type DT_UNKNOWN from readdir or scandir. */
    /* Fall back to calling stat/lstat in that case. */
    /* Also works for symbolic links to directories. */
    if (d->d_type != DT_UNKNOWN && (!opts.follow_symlinks || d->d_type != DT_LNK) && !need_dev) {
        out->is_symlink = (d->d_type == DT_LNK);
        out->is_dir = (d->d_type == DT_DIR);
        out->is_named_pipe = (d->d_type == DT_FIFO || d->d_type == DT_SOCK);
        return 0;
    }
#endif

    char *full_path;
    struct stat s;
    ag_asprintf(&full_path, "%s/%s", path, d->d_name);

    int rc = opts.follow_symlinks ? stat(full_path, &s) : lstat(full_path, &s);
    if (rc != 0 && opts.follow_symlinks && (errno == ENOENT || errno == ENOTDIR)) {
        /* Broken symlink. */
        rc = lstat(full_path, &s);
    }
    free(full_path);
    if (rc != 0) {
        return -1;
    }

    out->is_symlink = S_ISLNK(s.st_mode);
    out->is_dir = S_ISDIR(s.st_mode);
    out->is_named_pipe = S_ISFIFO(s.st_mode)
#ifdef S_ISSOCK
                         || S_ISSOCK(s.st_mode)
#endif
        ;
    out->dev = s.st_dev;
    return 0;
#endif
}


void ag_asprintf(char **ret, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    if (vasprintf(ret, fmt, args) == -1) {
        die("vasprintf returned -1");
    }
    va_end(args);
}

void die(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vplog(LOG_LEVEL_ERR, fmt, args);
    va_end(args);
    exit(2);
}

#ifndef HAVE_FGETLN
char *fgetln(FILE *fp, size_t *lenp) {
    char *buf = NULL;
    int c, used = 0, len = 0;

    flockfile(fp);
    while ((c = getc_unlocked(fp)) != EOF) {
        if (!buf || len >= used) {
            size_t nsize;
            char *newbuf;
            nsize = used + BUFSIZ;
            if (!(newbuf = realloc(buf, nsize))) {
                funlockfile(fp);
                if (buf)
                    free(buf);
                return NULL;
            }
            buf = newbuf;
            used = nsize;
        }
        buf[len++] = c;
        if (c == '\n') {
            break;
        }
    }
    funlockfile(fp);
    *lenp = len;
    return buf;
}
#endif

#ifndef HAVE_GETLINE
/*
 * Do it yourself getline() implementation
 */
ssize_t getline(char **lineptr, size_t *n, FILE *stream) {
    size_t len = 0;
    char *srcln = NULL;
    char *newlnptr = NULL;

    /* get line, bail on error */
    if (!(srcln = fgetln(stream, &len))) {
        return -1;
    }

    if (len >= *n) {
        /* line is too big for buffer, must realloc */
        /* double the buffer, bail on error */
        if (!(newlnptr = realloc(*lineptr, len * 2))) {
            return -1;
        }
        *lineptr = newlnptr;
        *n = len * 2;
    }

    memcpy(*lineptr, srcln, len);

#ifndef HAVE_FGETLN
    /* Our own implementation of fgetln() returns a malloc()d buffer that we
     * must free
     */
    free(srcln);
#endif

    (*lineptr)[len] = '\0';
    return len;
}
#endif

ssize_t buf_getline(const char **line, const char *buf, const size_t buf_len, const size_t buf_offset) {
    const char *cur = buf + buf_offset;
    const char *newline = memchr(cur, '\n', buf_len - buf_offset);
    *line = cur;
    return newline ? (ssize_t)(newline - cur) : (ssize_t)(buf_len - buf_offset);
}

#ifndef HAVE_REALPATH
/*
 * realpath() for Windows. Turns slashes into backslashes and calls _fullpath
 */
char *realpath(const char *path, char *resolved_path) {
    char *p;
    char tmp[_MAX_PATH + 1];
    strlcpy(tmp, path, sizeof(tmp));
    p = tmp;
    while (*p) {
        if (*p == '/') {
            *p = '\\';
        }
        p++;
    }
    return _fullpath(resolved_path, tmp, _MAX_PATH);
}
#endif

#ifndef HAVE_STRLCPY
size_t strlcpy(char *dst, const char *src, size_t size) {
    char *d = dst;
    const char *s = src;
    size_t n = size;

    /* Copy as many bytes as will fit */
    if (n != 0) {
        while (--n != 0) {
            if ((*d++ = *s++) == '\0') {
                break;
            }
        }
    }

    /* Not enough room in dst, add NUL and traverse rest of src */
    if (n == 0) {
        if (size != 0) {
            *d = '\0'; /* NUL-terminate dst */
        }

        while (*s++) {
        }
    }

    return (s - src - 1); /* count does not include NUL */
}
#endif

#ifndef HAVE_VASPRINTF
int vasprintf(char **ret, const char *fmt, va_list args) {
    int rv;
    *ret = NULL;
    va_list args2;
/* vsnprintf can destroy args, so we need to copy it for the second call */
#ifdef __va_copy
    /* non-standard macro, but usually exists */
    __va_copy(args2, args);
#elif va_copy
    /* C99 macro. We compile with -std=c89 but you never know */
    va_copy(args2, args);
#else
    /* Ancient compiler. This usually works but there are no guarantees. */
    memcpy(args2, args, sizeof(va_list));
#endif
    rv = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    if (rv < 0) {
        return rv;
    }
    *ret = malloc(++rv); /* vsnprintf doesn't count \0 */
    if (*ret == NULL) {
        return -1;
    }
    rv = vsnprintf(*ret, rv, fmt, args2);
    va_end(args2);
    if (rv < 0) {
        free(*ret);
    }
    return rv;
}
#endif
