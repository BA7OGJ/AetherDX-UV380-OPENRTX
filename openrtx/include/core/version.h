/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VERSION_H
#define VERSION_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Version string of this firmware build, generated at build time from the
 * project version and the git revision, e.g. "v0.5.0 2c1f14f4".
 */
extern const char * const aetherdxVersion;

#ifdef __cplusplus
}
#endif

#endif /* VERSION_H */
