// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
//
// §21.7 *The `return` statement* (v0.361; the sentence "Compound statements
// carry no special grant." was added in v0.230 by #2257's ruling): "A callable
// may equally end with an `if`/`elif`/`else`, a `try`/`catch`/`finally`, or any
// other compound statement: a compound statement satisfies the every-exit-path
// rule by ordinary reachability over its completion edges - it counts as
// exiting on every path exactly when no path through it completes normally
// (... a `try` exits when ... the `try` body and every `catch` arm do)."
//
// This row pins the CATCH-ARM-RETURNS shape, which no row pinned: the try body
// returns a value and the catch arm returns a value, so the trailing
// `try`/`catch` exits on every path and NO trailing `return` is required. The
// throwing-arm variants are pinned by
// `sema_ret_path__try_return_catch_block_throw_ok`,
// `sema_ret_path__try_return_catch_rethrow_ok` and
// `sema_ret_path__try_return_catch_throw_new_ok`; an arm that RETURNS was not.
//
// The catch arm is a STATEMENT-form arm body (§19.2 / A.7 ArmBody: it ends
// with the statement's `;`).
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M; class C public method F(): int try return 1; catch ArgumentException => return 2; end; end F; end C;

// NODIAG-NOT: error
// NODIAG-NOT: §
