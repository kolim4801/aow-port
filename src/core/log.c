/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#include <stdarg.h>

static const char *const level_names[] = {
    "TRACE", "DEBUG", "INFO", "WARN", "ERROR", "FATAL"
};
static aow_log_level_t log_level = AOW_LOG_INFO;
static aow_log_sink_fn log_sink;
static void *log_userdata;
static FILE *log_file;

const char *aow_log_level_name(aow_log_level_t level)
{
    if ((unsigned)level > AOW_LOG_FATAL)
        return NULL;
    return level_names[level];
}

void aow_log_set_level(aow_log_level_t level)
{
    if (aow_log_level_name(level))
        log_level = level;
}

aow_log_level_t aow_log_get_level(void)
{
    return log_level;
}

bool aow_log_parse_level(const char *text, aow_log_level_t *level)
{
    for (unsigned index = AOW_LOG_TRACE; index <= AOW_LOG_FATAL; ++index) {
        const char *name = level_names[index];
        const char *cursor = text;
        while (*name) {
            char ch = *cursor;
            if (ch >= 'a' && ch <= 'z')
                ch = (char)(ch - 'a' + 'A');
            if (ch != *name)
                break;
            ++cursor;
            ++name;
        }
        if (*name == '\0' && *cursor == '\0') {
            *level = (aow_log_level_t)index;
            return true;
        }
    }
    return false;
}

void aow_log_set_sink(aow_log_sink_fn sink, void *userdata)
{
    log_sink = sink;
    log_userdata = userdata;
}

void aow_log_set_file(FILE *file)
{
    log_file = file;
}

void aow_logf(aow_log_level_t level, const char *subsystem, const char *fmt, ...)
{
    const char *name = aow_log_level_name(level);
    if (!name || !fmt || level < log_level)
        return;
    if (!subsystem)
        subsystem = "core";

    va_list args;
    va_start(args, fmt);
    if (log_sink) {
        char local[256];
        va_list copy;
        va_copy(copy, args);
        int length = vsnprintf(local, sizeof local, fmt, copy);
        va_end(copy);
        if (length >= 0 && (size_t)length < sizeof local) {
            log_sink(level, subsystem, local, log_userdata);
        } else if (length >= 0) {
            char *message = aow_malloc((size_t)length + 1);
            if (message) {
                if (vsnprintf(message, (size_t)length + 1, fmt, args) >= 0)
                    log_sink(level, subsystem, message, log_userdata);
                aow_free(message);
            } else {
                log_sink(level, subsystem, local, log_userdata);
            }
        }
    } else {
        FILE *file = log_file ? log_file : stderr;
        fprintf(file, "[%s] %s: ", name, subsystem);
        vfprintf(file, fmt, args);
        fputc('\n', file);
        if (level >= AOW_LOG_ERROR)
            fflush(file);
    }
    va_end(args);
}
