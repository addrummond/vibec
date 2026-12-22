#pragma once
typedef char *va_list;
#define va_start(ap, last) ((ap) = __kr_va_start)
#define va_end(ap) ((void)0)
#define va_copy(dst, src) ((dst) = (src))
#define va_arg(ap, t) __kr_va_arg(ap, t)
