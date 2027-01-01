/* SPDX-License-Identifier: MIT
 *
 * Messages of clc for whoever called it.
 */
#ifndef CLC_LOG_H
#define CLC_LOG_H

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clc.h"

#ifdef __GNUC__
__attribute__((format(printf, 3, 4)))
#endif
static inline void
clc_log(clc_msg_callback to, void *priv, const char *fmt, ...)
{
   char *text = NULL;
   va_list args;
   va_start(args, fmt);
   const int n = vasprintf(&text, fmt, args);
   va_end(args);
   if (n >= 0) {
      to(priv, text);
      free(text);
   }
}

/* Whether the environment asks for it: CLC_DEBUG=dump_spirv,dump_llvm */
static inline bool
clc_debug(const char *what)
{
   const char *wanted = getenv("CLC_DEBUG");
   return wanted && strstr(wanted, what);
}

#define clc_error(log, ...) \
   ((log) && (log)->error ? clc_log((log)->error, (log)->priv, __VA_ARGS__) : (void)0)
#define clc_warning(log, ...) \
   ((log) && (log)->warning ? clc_log((log)->warning, (log)->priv, __VA_ARGS__) : (void)0)

#endif
