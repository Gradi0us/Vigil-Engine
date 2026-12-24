// Chỉ chèn trước nt_crt.c: clang chưa chắc có CMPLX trong complex.h
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <complex.h>
#ifndef CMPLX
#define CMPLX(a, b) ((double _Complex){ (a), (b) })
#endif
#ifndef CMPLXF
#define CMPLXF(a, b) ((float _Complex){ (a), (b) })
#endif
