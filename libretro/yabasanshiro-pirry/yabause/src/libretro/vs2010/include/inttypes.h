/* <inttypes.h> for Visual Studio 2010 and the Xbox 360 XDK, which do not have it
   (MSVC ships it from 2013 on). Only the printf macros the emulator uses.
   This directory is only on the include path of the VS2010 configurations. */
#ifndef YAB_VS2010_INTTYPES_H
#define YAB_VS2010_INTTYPES_H

#include <stdint.h>

#ifndef PRId64
#define PRId64 "I64d"
#define PRIi64 "I64i"
#define PRIu64 "I64u"
#define PRIx64 "I64x"
#define PRIX64 "I64X"
#endif
#ifndef PRId32
#define PRId32 "d"
#define PRIi32 "i"
#define PRIu32 "u"
#define PRIx32 "x"
#define PRIX32 "X"
#endif
#ifndef PRIuPTR
#define PRIuPTR "Iu"
#define PRIxPTR "Ix"
#endif

#endif
