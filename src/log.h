#ifndef LOG_H
#define LOG_H

#include <stdarg.h>

#include "config.h"

#ifdef HAVE_PTHREAD_H
#include <pthread.h>
#endif

extern pthread_mutex_t print_mtx;

enum log_level {
    LOG_LEVEL_DEBUG = 1,
    LOG_LEVEL_ERR = 2,
    LOG_LEVEL_NONE = 10
};

void set_log_level(enum log_level threshold);

extern enum log_level log_threshold;
void log_debug_impl(const char *fmt, ...);
#define log_debug(...)                          \
    do {                                        \
        if (log_threshold == LOG_LEVEL_DEBUG) { \
            log_debug_impl(__VA_ARGS__);        \
        }                                       \
    } while (0)
void log_err(const char *fmt, ...);

void vplog(const unsigned int level, const char *fmt, va_list args);

#endif
