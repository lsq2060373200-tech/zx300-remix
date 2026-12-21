/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ZX300_OUTPUT_ROUTE_H
#define ZX300_OUTPUT_ROUTE_H
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
enum { ZX300_OUTPUT_WIRED, ZX300_OUTPUT_BALANCED };
#define ZX300_OUTPUT_FILE "/.rockbox/zx300-output.txt"
/* The host-side file behind the Rockbox VFS path above. The VFS treats a path
 * that already starts with PIVOT_ROOT as-is, so this can be used from the app
 * when the VFS path cannot be written. */
#define ZX300_OUTPUT_HOST_FILE "/tmp/zx300-ui/root/.rockbox/zx300-output.txt"
static inline const char *zx300_output_amp(int mode)
{
    return mode == ZX300_OUTPUT_WIRED ? "smaster-se" :
           mode == ZX300_OUTPUT_BALANCED ? "smaster-btl" : NULL;
}
static inline bool zx300_output_parse(const char *data, size_t size, int *mode)
{
    if (!data || !mode) return false;
    if (size && data[size-1] == '\n') --size;
    if (size == 5 && !memcmp(data, "wired", 5)) {
        *mode = ZX300_OUTPUT_WIRED; return true;
    }
    if (size == 8 && !memcmp(data, "balanced", 8)) {
        *mode = ZX300_OUTPUT_BALANCED; return true;
    }
    return false;
}
#endif
