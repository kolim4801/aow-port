/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_core.h"

#define STRINGIFY_INNER(value) #value
#define STRINGIFY(value) STRINGIFY_INNER(value)
#define VERSION STRINGIFY(AOW_VERSION_MAJOR) "." STRINGIFY(AOW_VERSION_MINOR) "." \
    STRINGIFY(AOW_VERSION_PATCH)

const char *aow_version_string(void)
{
    return VERSION;
}

const char *aow_build_info(void)
{
#ifdef NDEBUG
    return "aow-port " VERSION " (C11, NDEBUG)";
#else
    return "aow-port " VERSION " (C11, assertions enabled)";
#endif
}
