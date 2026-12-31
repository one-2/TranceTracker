// config.h for the vendored libmp3lame (../vendor/lame), in place of its ./configure. Every target
// builds it from here: gcc, clang (Android, web) and MSVC. No SIMD, no nasm, no mpglib decoder.
#pragma once

#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1

// ./configure defines this type, and LAME's own headers use it.
typedef float ieee754_float32_t;
