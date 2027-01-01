/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Dirk Reich (DO1XX) */

/* Minimal test harness: CHECK(cond) counts failures, main returns them. */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>
static int check_failures;
#define CHECK(c) do { if (!(c)) { check_failures++; \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); \
    if (_a != _b) { check_failures++; fprintf(stderr, \
    "%s:%d: %s = %lld, expected %s = %lld\n", __FILE__, __LINE__, #a, _a, #b, _b); } } while (0)
#define CHECK_DONE() (fprintf(stderr, "%s: %d failure(s)\n", __FILE__, check_failures), check_failures ? 1 : 0)
#endif
