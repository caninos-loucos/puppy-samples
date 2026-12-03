#ifndef ATB_HOST_UTIL_H
#define ATB_HOST_UTIL_H
#define BUILD_ASSERT(c,m) _Static_assert(c,m)
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define ARG_UNUSED(x) ((void)(x))
#endif
