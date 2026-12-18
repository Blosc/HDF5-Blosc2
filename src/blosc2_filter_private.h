#ifndef FILTER_BLOSC2_PRIVATE_H
#define FILTER_BLOSC2_PRIVATE_H

#include "blosc2_filter.h"
#include "hdf5.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Define PUSH_ERR macro for error reporting */
#if defined(__GNUC__)
#define PUSH_ERR(func, minor, str, ...) H5Epush(H5E_DEFAULT, __FILE__, func, __LINE__, H5E_ERR_CLS, H5E_PLINE, minor, str, ##__VA_ARGS__)
#elif defined(_MSC_VER)
#define PUSH_ERR(func, minor, str, ...) H5Epush(H5E_DEFAULT, __FILE__, func, __LINE__, H5E_ERR_CLS, H5E_PLINE, minor, str, __VA_ARGS__)
#else
/* This version is portable but it's better to use compiler-supported
   approaches for handling the trailing comma issue when possible. */
#define PUSH_ERR(func, minor, ...) H5Epush(H5E_DEFAULT, __FILE__, func, __LINE__, H5E_ERR_CLS, H5E_PLINE, minor, __VA_ARGS__)
#endif	/* defined(__GNUC__) */

/* Private functions used by both .c files */
void init_blosc2_threadsafe(void);
const void *blosc2_get_filter_struct(void);

#ifdef __cplusplus
}
#endif

#endif
