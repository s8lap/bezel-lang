// Clean-compile ACCEPT control: bezelc -c must exit zero and emit no diagnostics.
//
// §21.7 *The `return` statement* (v0.361; the sentence "Compound statements
// carry no special grant." was added in v0.230 by #2257's ruling): a trailing
// `try`/`catch` satisfies the every-exit-path rule "when the `try` body and
// every `catch` arm do" - the quantifier is over EVERY arm, so a catch block
// with more than one arm is total only when EVERY arm exits.
//
// This row pins the MULTI-ARM admitting twin of
// `sema_ret_path__try_return_catch_one_arm_falls_through_diagnoses`: two catch
// arms, both exiting (each a `do ... end` block whose body returns), so the
// trailing `try`/`catch` exits on every path and NO trailing `return` is
// required.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
class C
  public method F(): int
    try
      return 1;
    catch
      ArgumentException => do return 2; end,
      InvalidOperationException => do return 3; end
    end try;
  end F;
end C;

// NODIAG-NOT: error
// NODIAG-NOT: §
