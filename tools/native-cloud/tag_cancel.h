/* SPDX-License-Identifier: MIT */
#ifndef ZX300_TAG_CANCEL_H
#define ZX300_TAG_CANCEL_H

#include <signal.h>

/* Per-process flag set by the auto-cache child's SIGTERM handler. */
static volatile sig_atomic_t zx_tag_cancel_requested;

#endif
