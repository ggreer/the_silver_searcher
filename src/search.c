#include "search.h"
#include "print.h"
#include "scandir.h"

static __thread ag_stats worker_stats;

static int filename_only_output(void) {
    return opts.print_filename_only || opts.print_nonmatching_files || opts.print_all_paths;
}

/* Returns number of matches or -1 if skipped. */
ssize_t search_buf(const char *buf, const size_t buf_len, const char *dir_full_path, int binary, int line_by_line) {
    /* binary: 1 = yes, 0 = no, -1 = unknown, call is_binary() */
    size_t buf_offset = 0;

    /* if not using mmap, binary files have already been skipped */
    if (binary == -1 && !opts.search_binary_files && opts.mmap) {
        binary = is_binary((const void *)buf, buf_len);
        if (binary) {
            log_debug("File %s is binary. Skipping...", dir_full_path);
            return -1;
        }
    }

    size_t matches_len = 0;
    match_t *matches;
    size_t matches_size;
    size_t matches_spare;

    if (opts.invert_match) {
        /* If we are going to invert the set of matches at the end, we will need
         * one extra match struct, even if there are no matches at all. So make
         * sure we have a nonempty array; and make sure we always have spare
         * capacity for one extra.
         */
        matches_size = 100;
        matches = ag_malloc(matches_size * sizeof(match_t));
        matches_spare = 1;
    } else {
        matches_size = 0;
        matches = NULL;
        matches_spare = 0;
    }

    if (!opts.literal && opts.query_len == 1 && opts.query[0] == '.') {
        matches_size = 1;
        matches = matches == NULL ? ag_malloc(matches_size * sizeof(match_t)) : matches;
        matches[0].start = 0;
        matches[0].end = buf_len;
        matches_len = 1;
    } else if (opts.literal) {
        const char *match_ptr = buf;

        while (buf_offset < buf_len) {
            match_ptr = literal_strnstr(match_ptr, buf_len - buf_offset);

            if (match_ptr == NULL) {
                break;
            }

            if (opts.word_regexp) {
                const char *start = match_ptr;
                const char *end = match_ptr + opts.query_len;

                /* Check whether both start and end of the match lie on a word
                 * boundary
                 */
                if ((start == buf ||
                     is_wordchar(*(start - 1)) != opts.literal_starts_wordchar) &&
                    (end == buf + buf_len ||
                     is_wordchar(*end) != opts.literal_ends_wordchar)) {
                    /* It's a match */
                } else {
                    /* It's not a match */
                    match_ptr += find_skip_lookup[0] - opts.query_len + 1;
                    buf_offset = match_ptr - buf;
                    continue;
                }
            }

            realloc_matches(&matches, &matches_size, matches_len + matches_spare);

            matches[matches_len].start = match_ptr - buf;
            matches[matches_len].end = matches[matches_len].start + opts.query_len;
            buf_offset = matches[matches_len].end;
            log_debug("Match found. File %s, offset %lu bytes.", dir_full_path, matches[matches_len].start);
            matches_len++;
            match_ptr += opts.query_len;

            if (opts.max_matches_per_file > 0 && matches_len >= opts.max_matches_per_file) {
                log_err("Too many matches in %s. Skipping the rest of this file.", dir_full_path);
                break;
            }
        }
    } else {
        pcre2_match_data *match_data = get_match_data();
        if (match_data == NULL) {
            log_regex_match_error(PCRE2_ERROR_NOMEMORY, dir_full_path);
            free(matches);
            return -1;
        }

        uint32_t regex_options = 0;
        pcre2_pattern_info(opts.re, PCRE2_INFO_ALLOPTIONS, &regex_options);
        const PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(match_data);
        int rc = PCRE2_ERROR_NOMATCH;

        while (buf_offset < buf_len) {
            const char *subject = buf + buf_offset;
            size_t subject_len = opts.multiline ? buf_len - buf_offset : (size_t)buf_getline(&subject, buf, buf_len, buf_offset);
            size_t start_offset = 0;

            while (start_offset < subject_len) {
                rc = pcre2_match(opts.re, (PCRE2_SPTR)subject, subject_len, start_offset, 0, match_data, NULL);
                if (rc < 0) {
                    break;
                }

                realloc_matches(&matches, &matches_size, matches_len + matches_spare);
                matches[matches_len].start = buf_offset + offsets[0];
                matches[matches_len].end = buf_offset + offsets[1];
                log_debug("Regex match found. File %s, offset %zu bytes.", dir_full_path, matches[matches_len].start);
                matches_len++;

                if (opts.max_matches_per_file > 0 && matches_len >= opts.max_matches_per_file) {
                    log_err("Too many matches in %s. Skipping the rest of this file.", dir_full_path);
                    goto regex_done;
                }

                start_offset = offsets[1];
                if (offsets[0] == offsets[1]) {
                    start_offset++;
                    if (regex_options & PCRE2_UTF) {
                        while (start_offset < subject_len && (subject[start_offset] & 0xc0) == 0x80) {
                            start_offset++;
                        }
                    }
                }
            }
            if (rc < 0 && rc != PCRE2_ERROR_NOMATCH) {
                break;
            }
            buf_offset += subject_len;
            if (buf_offset < buf_len) {
                buf_offset++; /* Skip the newline in line-by-line mode. */
            }
        }

    regex_done:
        if (rc < 0 && rc != PCRE2_ERROR_NOMATCH) {
            log_regex_match_error(rc, dir_full_path);
            free(matches);
            return -1;
        }
    }

    if (opts.invert_match) {
        matches_len = invert_matches(buf, buf_len, matches, matches_len);
    }

    if (opts.stats) {
        ag_stats *totals = opts.search_stream ? &stats : &worker_stats;
        totals->total_bytes += buf_len;
        totals->total_files++;
        totals->total_matches += matches_len;
        if (matches_len > 0) {
            totals->total_file_matches++;
        }
    }

    int defer_print = line_by_line && !opts.search_stream && filename_only_output();
    if (!defer_print && !opts.print_nonmatching_files && (matches_len > 0 || opts.print_all_paths)) {
        if (binary == -1 && !opts.print_filename_only) {
            binary = is_binary((const void *)buf, buf_len);
        }
        pthread_mutex_lock(&print_mtx);
        if (opts.print_filename_only) {
            if (opts.print_count) {
                print_path_count(dir_full_path, opts.path_sep, (size_t)matches_len);
            } else {
                print_path(dir_full_path, opts.path_sep);
            }
        } else if (binary) {
            print_binary_file_matches(dir_full_path);
        } else {
            print_file_matches(dir_full_path, buf, buf_len, matches, matches_len, line_by_line);
        }
        opts.match_found = 1;
        pthread_mutex_unlock(&print_mtx);
    } else if (!defer_print && opts.search_stream && opts.passthrough) {
        fprintf(out_fd, "%s", buf);
    } else if (!defer_print) {
        log_debug("No match in %s", dir_full_path);
    }

    if (matches_len == 0 && line_by_line) {
        print_context_append(buf, buf_len - (buf_len > 0 && buf[buf_len - 1] == '\n' ? 1 : 0));
    }

    if (matches_size > 0) {
        free(matches);
    }

    /* FIXME: handle case where matches_len > SSIZE_MAX */
    return (ssize_t)matches_len;
}

/* Return value: -1 if skipped, otherwise # of matches */
/* TODO: this will only match single lines. multi-line regexes silently don't match */
ssize_t search_stream(FILE *stream, const char *path) {
    char *line = NULL;
    ssize_t matches_count = 0;
    ssize_t line_len = 0;
    size_t line_cap = 0;

    print_init_context();

    while ((line_len = getline(&line, &line_cap, stream)) > 0) {
        ssize_t result = search_buf(line, line_len, path, 0, 1);
        if (result > 0) {
            if (matches_count == -1) {
                matches_count = 0;
            }
            matches_count += result;
        } else if (matches_count <= 0 && result == -1) {
            matches_count = -1;
        }
        if (line[line_len - 1] == '\n') {
            line_len--;
        }
        if (opts.after) {
            pthread_mutex_lock(&print_mtx);
        }
        print_trailing_context(path, line, line_len);
        if (opts.after) {
            pthread_mutex_unlock(&print_mtx);
        }
    }

    if (matches_count > 0) {
        pthread_mutex_lock(&print_mtx);
        opts.match_found = 1;
        pthread_mutex_unlock(&print_mtx);
    }

    /* Filename-only modes were deferred by search_buf(); print once. */
    if (!opts.search_stream && filename_only_output()) {
        pthread_mutex_lock(&print_mtx);
        if (opts.print_filename_only && matches_count > 0) {
            if (opts.print_count) {
                print_path_count(path, opts.path_sep, (size_t)matches_count);
            } else {
                print_path(path, opts.path_sep);
            }
            opts.match_found = 1;
        } else if (opts.print_all_paths) {
            print_path(path, opts.path_sep);
            opts.match_found = 1;
        } else if (opts.print_nonmatching_files && matches_count == 0) {
            print_path(path, opts.path_sep);
            opts.match_found = 1;
        }
        pthread_mutex_unlock(&print_mtx);
    }

    free(line);
    print_cleanup_context();
    return matches_count;
}

/* Reuse one buffer per worker for small files.
 * mmap() overhead isn't worth it for small files,
 * but we also don't want to put a ton of stuff on the heap,
 * so don't use it for files >256KB
 */
#define READ_BUFFER_SIZE (256 * 1024)

static void search_file(const char *file_full_path, char **read_buffer) {
#ifndef _WIN32
    int mapped = FALSE;
#else
    (void)read_buffer;
#endif
    int fd = -1;
    size_t f_len = 0;
    char *buf = NULL;
    struct stat statbuf;
    int rv = 0;
    int matches_count = -1;
    FILE *fp = NULL;
    int binary_classified = -1; /* 0 once the read() path has sampled the file */

    fd = open(file_full_path, O_RDONLY);
    if (fd < 0) {
        /* XXXX: strerror is not thread-safe */
        log_err("Skipping %s: Error opening file: %s", file_full_path, strerror(errno));
        goto cleanup;
    }

    /* Stat through the open fd, so a path that changes between a
     * separate stat() and open() cannot confuse the checks below. */
    rv = fstat(fd, &statbuf);
    if (rv != 0) {
        log_err("Skipping %s: Error fstat()ing file.", file_full_path);
        goto cleanup;
    }

    if (opts.stdout_inode != 0 && opts.stdout_inode == statbuf.st_ino) {
        log_debug("Skipping %s: stdout is redirected to it", file_full_path);
        goto cleanup;
    }

    // handling only regular files and FIFOs
    if (!S_ISREG(statbuf.st_mode) && !S_ISFIFO(statbuf.st_mode)) {
        log_debug("Skipping %s: Mode %u is not a file.", file_full_path, statbuf.st_mode);
        goto cleanup;
    }

    print_init_context();

    if (statbuf.st_mode & S_IFIFO) {
        log_debug("%s is a named pipe. stream searching", file_full_path);
        fp = fdopen(fd, "r");
        if (!fp) {
            log_err("Skipping %s: %s", file_full_path, strerror(errno));
            goto cleanup;
        }
        fd = -1; /* fclose owns the descriptor now. */
        matches_count = search_stream(fp, file_full_path);
        fclose(fp);
        goto cleanup;
    }

    if (statbuf.st_size > SSIZE_MAX) {
        log_err("Skipping %s: File is too large for this platform (%jd bytes, max %ju bytes).",
                file_full_path, statbuf.st_size, SSIZE_MAX);
        goto cleanup;
    }
    f_len = statbuf.st_size;

    if (f_len == 0) {
        if (opts.query[0] == '.' && opts.query_len == 1 && !opts.literal && opts.search_all_files) {
            matches_count = search_buf("", f_len, file_full_path, -1, 0);
        } else {
            log_debug("Skipping %s: file is empty.", file_full_path);
        }
        goto cleanup;
    }

#ifdef _WIN32
    {
        HANDLE hmmap = CreateFileMapping(
            (HANDLE)_get_osfhandle(fd), 0, PAGE_READONLY, 0, 0, NULL);
        if (hmmap != NULL) {
            buf = (char *)MapViewOfFile(hmmap, FILE_MAP_READ, 0, 0, f_len);
            CloseHandle(hmmap);
        }
    }
    if (buf == NULL) {
        FormatMessageA(
            FORMAT_MESSAGE_ALLOCATE_BUFFER |
                FORMAT_MESSAGE_FROM_SYSTEM |
                FORMAT_MESSAGE_IGNORE_INSERTS,
            NULL, GetLastError(), 0, (void *)&buf, 0, NULL);
        log_err("File %s failed to load: %s.", file_full_path, buf);
        LocalFree((void *)buf);
        goto cleanup;
    }
#else

    mapped = opts.mmap == TRUE || (opts.mmap == MMAP_AUTO && f_len > READ_BUFFER_SIZE);
    if (mapped) {
        buf = mmap(0, f_len, PROT_READ, MAP_PRIVATE, fd, 0);
        if (buf == MAP_FAILED) {
            log_err("File %s failed to load: %s.", file_full_path, strerror(errno));
            goto cleanup;
        }
    } else {
        if (f_len <= READ_BUFFER_SIZE) {
            if (!*read_buffer) {
                *read_buffer = ag_malloc(READ_BUFFER_SIZE);
            }
            buf = *read_buffer;
        } else {
            buf = ag_malloc(f_len);
        }

        /* Read small files before calling is_binary() on them.
         * When mmap is disabled, & we're ignoring binary files, & the file is big,
         * only read enough for is_binary() (512 bytes). */
        size_t bytes_read = 0;
        size_t sample_len = opts.search_binary_files ? 0 : (f_len <= READ_BUFFER_SIZE ? f_len : 512);
        while (bytes_read < f_len) {
            size_t end = bytes_read < sample_len ? sample_len : f_len;
            ssize_t count = read(fd, buf + bytes_read, end - bytes_read);
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                log_err("Skipping %s: Error reading file: %s", file_full_path,
                        count < 0 ? strerror(errno) : "unexpected end of file");
                goto cleanup;
            }
            bytes_read += count;
            if (bytes_read == sample_len && is_binary(buf, sample_len) &&
                (!opts.search_zip_files || is_zipped(buf, sample_len) == AG_NO_COMPRESSION)) {
                log_debug("File %s is binary. Skipping...", file_full_path);
                goto cleanup;
            }
        }
        if (!opts.search_binary_files) {
            /* The sample above already classified the file as text, so
             * search_buf() does not need to scan it a second time. */
            binary_classified = 0;
        }
    }
#endif

    if (opts.search_zip_files) {
        ag_compression_type zip_type = is_zipped(buf, f_len);
        if (zip_type != AG_NO_COMPRESSION) {
#if HAVE_FOPENCOOKIE
            log_debug("%s is a compressed file. stream searching", file_full_path);
            if (lseek(fd, 0, SEEK_SET) == (off_t)-1) {
                log_err("Skipping %s: Error rewinding file: %s", file_full_path, strerror(errno));
                goto cleanup;
            }
            fp = decompress_open(fd, "r", zip_type);
            fd = -1; /* decompress_open takes ownership even on error. */
            if (fp == NULL) {
                log_err("Skipping %s: Unsupported or unreadable compression type.", file_full_path);
                goto cleanup;
            }
            matches_count = search_stream(fp, file_full_path);
            fclose(fp);
#else
            if (f_len > INT_MAX) {
                log_err("Skipping %s: Compressed file is too large for the decompressor.", file_full_path);
                goto cleanup;
            }
            int _buf_len;
            char *_buf = decompress(zip_type, buf, f_len, file_full_path, &_buf_len);
            if (_buf == NULL || _buf_len == 0) {
                log_err("Cannot decompress zipped file %s", file_full_path);
                goto cleanup;
            }
            matches_count = search_buf(_buf, _buf_len, file_full_path, -1, 0);
            free(_buf);
#endif
            goto cleanup;
        }
    }

    matches_count = search_buf(buf, f_len, file_full_path, binary_classified, 0);

cleanup:

    if (opts.print_nonmatching_files && matches_count == 0) {
        pthread_mutex_lock(&print_mtx);
        print_path(file_full_path, opts.path_sep);
        opts.match_found = 1;
        pthread_mutex_unlock(&print_mtx);
    }

    print_cleanup_context();
    if (buf != NULL) {
#ifdef _WIN32
        UnmapViewOfFile(buf);
#else
        if (mapped) {
            if (buf != MAP_FAILED) {
                munmap(buf, f_len);
            }
        } else if (buf != *read_buffer) {
            free(buf);
        }
#endif
    }
    if (fd != -1) {
        close(fd);
    }
}

/* Each directory keeps its parent until we're done traversing all its children.
 * Ignore rules & symlink loop detection are local to this branch of the walk. */
typedef struct directory {
    struct directory *parent;
    unsigned int refs;
    ignores *ig;
    const char *base_path;
    int depth;
    dev_t original_dev;
    dev_t dev;
    ino_t ino;
} directory_t;

#define FILE_BATCH_SIZE 16
typedef struct work {
    struct work *next;
    directory_t *dir; /* NULL for a bunch of regular files */
    size_t count;
    char *paths[FILE_BATCH_SIZE];
} work_t;

static work_t *head, *tail;
static size_t active_workers;
static pthread_cond_t work_ready = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t queue_mtx = PTHREAD_MUTEX_INITIALIZER;

static void enqueue(work_t *work) {
    pthread_mutex_lock(&queue_mtx);
    if (tail) {
        tail->next = work;
    } else {
        head = work;
    }
    tail = work;
    pthread_cond_signal(&work_ready);
    pthread_mutex_unlock(&queue_mtx);
}

static void enqueue_dir(directory_t *dir, char *path) {
    work_t *work = ag_calloc(1, sizeof(work_t));
    work->dir = dir;
    work->paths[0] = path;
    enqueue(work);
}

void enqueue_root(const char *base_path, const char *path) {
    directory_t *dir = ag_calloc(1, sizeof(directory_t));
    dir->refs = 1;
    dir->ig = init_ignore(root_ignores, "", 0);
    dir->base_path = base_path;
#ifndef _WIN32
    if (opts.one_dev) {
        struct stat st;
        if (lstat(path, &st) == -1) {
            log_err("Failed to get device information for path %s. Skipping...", path);
        } else {
            dir->original_dev = st.st_dev;
        }
    }
#endif
    enqueue_dir(dir, ag_strdup(path));
}

static void release_dir(directory_t *dir) {
    while (dir && __atomic_sub_fetch(&dir->refs, 1, __ATOMIC_ACQ_REL) == 0) {
        directory_t *parent = dir->parent;
        cleanup_ignore(dir->ig);
        free(dir);
        dir = parent;
    }
}

static void search_dir(directory_t *current, const char *path, char **read_buffer) {
    ignores *ig = current->ig;
    const char *base_path = current->base_path;
    int depth = current->depth;
    dev_t original_dev = current->original_dev;
    struct dirent **dir_list = NULL;
    struct dirent *dir = NULL;
    scandir_baton_t scandir_baton;
    int results = 0;
    size_t base_path_len = 0;
    const char *path_start = path;

    char *dir_full_path = NULL;
    const char *ignore_file = NULL;
    int i;

#ifndef _WIN32
    struct stat st;
    if (stat(path, &st) == -1) {
        log_err("Error stat()ing: %s", path);
    } else {
        const directory_t *ancestor;
        current->dev = st.st_dev;
        current->ino = st.st_ino;
        for (ancestor = current->parent; ancestor; ancestor = ancestor->parent) {
            if (ancestor->dev == st.st_dev && ancestor->ino == st.st_ino) {
                log_err("Recursive directory loop: %s", path);
                return;
            }
        }
    }
#endif

    /* find .*ignore files to load ignore patterns from */
    for (i = 0; opts.skip_vcs_ignores ? (i == 0) : (ignore_pattern_files[i] != NULL); i++) {
        ignore_file = ignore_pattern_files[i];
        ag_asprintf(&dir_full_path, "%s/%s", path, ignore_file);
        load_ignore_patterns(ig, dir_full_path);
        free(dir_full_path);
        dir_full_path = NULL;
    }

    /* path_start is the part of path that isn't in base_path
     * base_path will have a trailing '/' because we put it there in parse_options
     */
    base_path_len = base_path ? strlen(base_path) : 0;
    for (i = 0; ((size_t)i < base_path_len) && (path[i]) && (base_path[i] == path[i]); i++) {
        path_start = path + i + 1;
    }
    log_debug("search_dir: path is '%s', base_path is '%s', path_start is '%s'", path, base_path, path_start);

    scandir_baton.ig = ig;
    /* Keep the original path for global filters. Local ignore files match
     * from the search root, regardless of how it was spelled on the command
     * line. init_ignore already tracks the directory below that root. */
    if (*path_start == '.') {
        path_start++;
    }
    size_t path_len = strlen(path);
    scandir_baton.global_offset = path_start - path;
    scandir_baton.relative_offset = path_len - ig->abs_path_len;
    scandir_baton.prefix_len = path_len + 1;
    scandir_baton.capacity = scandir_baton.prefix_len + 256;
    scandir_baton.path = ag_malloc(scandir_baton.capacity);
    memcpy(scandir_baton.path, path, path_len);
    scandir_baton.path[path_len] = '/';

    results = ag_scandir(path, &dir_list, &filename_filter, &scandir_baton);
    int scan_error = errno;
    free(scandir_baton.path);
    if (results == 0) {
        log_debug("No results found in directory %s", path);
        goto search_dir_cleanup;
    } else if (results == -1) {
        if (scan_error == ENOTDIR) {
            /* Not a directory. Probably a file. */
            if (depth == 0 && opts.paths_len == 1) {
                /* If we're only searching one file, don't print the filename header at the top. */
                if (opts.print_path == PATH_PRINT_DEFAULT || opts.print_path == PATH_PRINT_DEFAULT_EACH_LINE) {
                    opts.print_path = PATH_PRINT_NOTHING;
                }
                /* If we're only searching one file and --only-matching is specified, disable line numbers too. */
                if (opts.only_matching && opts.print_path == PATH_PRINT_NOTHING) {
                    opts.print_line_numbers = FALSE;
                }
            }
            search_file(path, read_buffer);
        } else {
            log_err("Error opening directory %s: %s", path, strerror(scan_error));
        }
        goto search_dir_cleanup;
    }

    work_t *batch = NULL;
    size_t batch_size = FILE_BATCH_SIZE;
    if (depth == 0) {
        batch_size = ag_min(batch_size, 1 + (results - 1) / opts.workers);
    }

    for (i = 0; i < results; i++) {
        dir = dir_list[i];
        ag_asprintf(&dir_full_path, "%s/%s", path, dir->d_name);

        ag_file_class_t fclass;
        if (classify_path(path, dir, opts.one_dev, &fclass) != 0) {
            log_err("Skipping %s: Error classifying file type.", dir->d_name);
            goto cleanup;
        }

#ifndef _WIN32
        if (opts.one_dev && fclass.dev != AG_NODEV && fclass.dev != original_dev) {
            log_debug("File %s crosses a device boundary (is probably a mount point.) Skipping...", dir->d_name);
            goto cleanup;
        }
#endif

        /* If a link points to a directory then we need to treat it as a directory. */
        if (!opts.follow_symlinks && fclass.is_symlink) {
            log_debug("File %s ignored becaused it's a symlink", dir->d_name);
            goto cleanup;
        }

        if (!fclass.is_dir) {
            if (opts.file_search_regex) {
                if (!regex_matches(opts.file_search_regex, dir_full_path)) {
                    log_debug("Skipping %s due to file_search_regex.", dir_full_path);
                    goto cleanup;
                } else if (opts.match_files) {
                    log_debug("match_files: file_search_regex matched for %s.", dir_full_path);
                    pthread_mutex_lock(&print_mtx);
                    print_path(dir_full_path, opts.path_sep);
                    opts.match_found = 1;
                    pthread_mutex_unlock(&print_mtx);
                    goto cleanup;
                }
            }

            if (opts.workers == 1 || (size_t)results <= batch_size) {
                search_file(dir_full_path, read_buffer);
            } else {
                if (!batch) {
                    batch = ag_calloc(1, sizeof(work_t));
                }
                batch->paths[batch->count++] = dir_full_path;
                dir_full_path = NULL;
                if (batch->count == batch_size) {
                    enqueue(batch);
                    batch = NULL;
                }
            }
        } else if (opts.recurse_dirs) {
            if (depth < opts.max_search_depth || opts.max_search_depth == -1) {
                directory_t *child = ag_calloc(1, sizeof(directory_t));
                child->parent = current;
                __atomic_add_fetch(&current->refs, 1, __ATOMIC_RELAXED);
                child->refs = 1;
                child->ig = init_ignore(ig, dir->d_name, strlen(dir->d_name));
                child->base_path = base_path;
                child->depth = depth + 1;
                child->original_dev = original_dev;
                if (opts.workers == 1) {
                    /* Preserve depth-first output order. */
                    search_dir(child, dir_full_path, read_buffer);
                    release_dir(child);
                } else {
                    enqueue_dir(child, dir_full_path);
                    dir_full_path = NULL;
                }
            } else {
                if (opts.max_search_depth == DEFAULT_MAX_SEARCH_DEPTH) {
                    /*
                     * If the user didn't intentionally specify a particular depth,
                     * this is a warning...
                     */
                    log_err("Skipping %s. Use the --depth option to search deeper.", dir_full_path);
                } else {
                    /* ... if they did, let's settle for debug. */
                    log_debug("Skipping %s. Use the --depth option to search deeper.", dir_full_path);
                }
            }
        }

    cleanup:
        free(dir);
        dir = NULL;
        free(dir_full_path);
    }
    if (batch) {
        enqueue(batch);
    }

search_dir_cleanup:
    free(dir_list);
}

void *search_file_worker(void *i) {
    int worker_id = *(int *)i;
    char *read_buffer = NULL;

    log_debug("Worker %i started", worker_id);
    pthread_mutex_lock(&queue_mtx);
    for (;;) {
        while (!head && active_workers) {
            pthread_cond_wait(&work_ready, &queue_mtx);
        }
        if (!head) {
            pthread_cond_broadcast(&work_ready);
            break;
        }
        work_t *work = head;
        head = head->next;
        if (!head) {
            tail = NULL;
        }
        active_workers++;
        pthread_mutex_unlock(&queue_mtx);

        if (work->dir) {
            search_dir(work->dir, work->paths[0], &read_buffer);
            release_dir(work->dir);
            free(work->paths[0]);
        } else {
            size_t j;
            for (j = 0; j < work->count; j++) {
                search_file(work->paths[j], &read_buffer);
                free(work->paths[j]);
            }
        }
        free(work);

        pthread_mutex_lock(&queue_mtx);
        active_workers--;
    }
    if (opts.stats) {
        stats.total_bytes += worker_stats.total_bytes;
        stats.total_files += worker_stats.total_files;
        stats.total_matches += worker_stats.total_matches;
        stats.total_file_matches += worker_stats.total_file_matches;
    }
    pthread_mutex_unlock(&queue_mtx);
    free_match_data();
    free(read_buffer);
    log_debug("Worker %i finished.", worker_id);
    return NULL;
}
