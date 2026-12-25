#ifndef SEARCH_H
#define SEARCH_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"

#ifdef HAVE_PTHREAD_H
#include <pthread.h>
#endif

#include "decompress.h"
#include "ignore.h"
#include "log.h"
#include "options.h"
#include "print.h"
#include "util.h"

ssize_t search_buf(const char *buf, const size_t buf_len, const char *dir_full_path, int binary, int line_by_line);
ssize_t search_stream(FILE *stream, const char *path);

void *search_file_worker(void *i);

void enqueue_root(const char *base_path, const char *path);

#endif
