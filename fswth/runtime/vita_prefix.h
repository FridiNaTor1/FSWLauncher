#pragma once
// Included before everything else on the Vita: its C library has macros of one letter in <ctype.h>, which are names in
// the original's functions. The standard library's own headers need them, so those come first.
#include <cctype>
#include <locale>
#undef _U
#undef _L
#undef _N
#undef _S
#undef _P
#undef _C
#undef _X
#undef _B
