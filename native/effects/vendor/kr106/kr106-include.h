#pragma once

// The KR-106 chorus, its files as listed in README.md, with their warnings off.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#if defined(_MSC_VER)
#pragma warning(push, 0)
#else
#pragma GCC system_header
#endif

#include "KR106Chorus.h"

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
