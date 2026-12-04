// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// §21.7 *The `return` statement* (v0.361; the sentence "Compound statements
// carry no special grant." was added in v0.230 by #2257's ruling), the
// reject-side twin of `sema_ret_path__try_return_catch_all_arms_return_ok`:
// a trailing `try`/`catch` is total "when the `try` body and EVERY `catch` arm
// do". One arm that falls through is enough to break it - the path that
// reaches that arm completes normally, so the callable needs a trailing
// `return` and is rejected without one.
//
// This row pins the quantifier over MORE THAN ONE arm: the first arm exits
// (returns), the second does not.
//
// CHECK: :{{[0-9]+}}:{{[0-9]+}}: method `F` has a return type but does not return a value on every path
// CHECK-SAME: (§21.7)

module M;
class C
  public method F(): int
    try
      return 1;
    catch
      ArgumentException => do return 2; end,
      InvalidOperationException => do var z: int := 5; end
    end try;
  end F;
end C;
