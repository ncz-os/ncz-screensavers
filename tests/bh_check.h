/* SPDX-License-Identifier: Apache-2.0 */
/* Always-active test check: unlike assert(), it survives -DNDEBUG (meson
 * release builds), so a test can never pass by compiling its checks away.
 * Keep setup and side effects outside the condition anyway. */
#ifndef BH_CHECK_H
#define BH_CHECK_H
#include <stdio.h>
#include <stdlib.h>
#define BH_CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)
#endif
