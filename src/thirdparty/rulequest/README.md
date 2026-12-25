# RuleQuest See5/C5.0 sample source (vendored, verbatim)

Provenance: `contrib/see5-public.tgz` (See5/C5.0 Release 1.17 sample
source, RuleQuest Research 2002), extracted 2026-12-25. The three files
(`defns.h`, `global.c`, `hooks.c`) are **unmodified** — do not edit them;
re-extract the tarball if the classification logic ever needs to change.

## Why they are here

The `predict` binary segfaulted under some gameplay inputs (see the
2026-12-25 incident). These fragments contain the exact classification
logic `predict` uses (`GetDescription` -> `Classify` -> `TreeClassify`),
so aitetris can classify **in-process** instead of driving the binary
over a pty. Training still shells out to `c5.0demo` (a working one-shot).

## Build contract

The fragments are not standalone TUs (hooks.c uses global.c's globals
without extern declarations; defns.h carries the type system). They are
compiled as **one C TU** by `rulequest.c`, which includes all three in
order. Required flags (original-code quirks, all benign on x86-64):

    -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast
    -Wno-parentheses -Wno-return-type -Wno-unused-parameter
    -Wno-maybe-uninitialized

Wired in: `build.sh`, `scripts/run-tests.sh`, `CMakeLists.txt`.

## Behavior notes that matter to callers

- `#define Of stdout` in defns.h: `Error()` prints to **stdout** and
  calls `exit(1)` for fatal error codes (NOMEM, NOFILE, MODELFILE, ...).
  Aitoris therefore keeps all inputs in-domain (see the value clamping in
  `src/c50.cpp`) and pre-checks file existence before loading.
- `GetNames(FILE*)` **closes the FILE it is passed** (hooks.c:284).
- `GetDescription(FILE*, Boolean Train)` reads exactly one case per call;
  with an explicit class list in .names (our case, `ClassAtt == 0`) the
  case line carries MaxAtt fields plus a trailing class field ("?").
- `FreeGlobals()` frees the trees/names; `GetNames` resets the parser
  state (ErrMsgs, MaxAtt, ...), so load -> free -> load cycles are safe.