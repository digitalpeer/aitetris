/* rulequest.c — single-TU compile of the RuleQuest See5/C5.0 sample
 * source fragments (defns.h, global.c, hooks.c from contrib/see5-public.tgz).
 *
 * The fragments are not standalone TUs: hooks.c references globals that
 * global.c defines (Delimiter, Fn, TRf, ...) without extern declarations,
 * and defns.h carries the type system + the `Of`/`Nil`/`false` macros.
 * RuleQuest's own build forced defns.h in via its makefiles; the 2002
 * original aitetris solved the same problem by including the fragments
 * into one TU. We do the same, as C (the fragments' native language):
 *
 *   gcc -c rulequest.c   ->  unmangled C symbols, callable from C++
 *                              through the mirror declarations in
 *                              src/c50_inproc.cpp.
 *
 * Required compiler flags (original-code quirks; see README.md):
 *   -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-parentheses
 *   -Wno-return-type -Wno-unused-parameter -Wno-maybe-uninitialized
 */
#include "defns.h"
#include "global.c"
#include "hooks.c"