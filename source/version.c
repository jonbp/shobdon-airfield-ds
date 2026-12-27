// What this ROM was built from, for the Credits page.  Compiled afresh every time (see the Makefile), so the date is always right.
#include <nds.h>
#include <nds/libversion.h>
#include "game.h"

#ifndef BLOCKSDS_VERSION
#define BLOCKSDS_VERSION ""                                 // make was run without build.sh
#endif
#ifndef BUILD_ID
#define BUILD_ID ""                                         // not in a git repository
#endif
#define STR_(x) #x
#define STR(x) STR_(x)

const char buildDate[] = __DATE__;                          // "Dec  4 2026"
const char buildId[] = BUILD_ID;                            // the git tag or commit
const char buildTools[] = "BlocksDS " BLOCKSDS_VERSION ", libnds " STR(_LIBNDS_MAJOR_) "." STR(_LIBNDS_MINOR_) "." STR(_LIBNDS_PATCH_);
const char buildCompiler[] = "GCC " __VERSION__;

// The C library's own reads a time zone from the environment, with all of scanf: 5 KB for something a DS does not have.
void tzset(void) {}
