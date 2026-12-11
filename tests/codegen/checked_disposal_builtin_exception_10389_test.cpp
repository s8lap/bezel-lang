// Codegen: checked disposal mode — a BUILT-IN `Exception` instance carries a
// per-instance disposed flag, so a member access on a disposed one raises
// DisposedAccessException (issue #10389 / §28.2 / §31.4, v0.361).
//
// §28.2: "any instance member access on a logically-disposed instance — an
// instance method call (including interface and virtual dispatch), a property
// or indexer accessor invocation, or a field access through the reference —
// raises DisposedAccessException", and "idempotent disposal implies a
// per-instance disposed flag … The check itself is a flag test on member
// entry".
//
// The uniform built-in exception block (§31.4: vtable@0, Message@8,
// InnerException@16, CauseChain@24, ParamName@32, SupersededChain@40,
// Offset@48, Line@56, Column@60) carried NO flag byte at all — the flag
// existed only for a USER class (`disposedFlagIndex`: slot 1, or slot 8 for a
// class deriving from a built-in exception). So a directly-constructed built-in
// exception had nothing to test, and every member access on a disposed one
// passed silently.
//
// MEASURED on the base (r30-c1 @ 0ff064590, `bezelc --checked-disposal`):
//
//   alias.ToString() on a disposed built-in `Exception` → prints
//       `System.Exception`, exit 0
//   alias.Message     on a disposed built-in `Exception` → prints an empty
//       line, exit 0
//
// Both are the rows below; both are RED on the base and GREEN with the fix.
// Each row prints `caught` from its catch arm, so the stdout oracle says the
// DISPOSED ACCESS was the fault that was caught — not merely that the
// program ended some other way.
//
// The rows use the issue's own repro shape — a CONDITIONAL kill, so §28.2's
// "use after a dominating explicit disposal" compile error does not reject
// the program (the kill is conditional, so the use is not dominated).

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedDisposal;

namespace {

// runChecked runs the program in CHECKED DISPOSAL MODE (§28.2 —
// DisposedAccessException on use-after-dispose) via the AOT harness — NOT the
// ASan memory net (runAotChecked); see support/aot_support.hpp.
JitResult runChecked(const std::string& program) {
    return runAotCheckedDisposal(program);
}

} // namespace


// ── §28.2 / §31.4: ToString() on a disposed built-in Exception ───────────

BEZEL_TEST(codegen_checked_disposal_builtin_exception_10389,
           spec_28_2_builtin_exception_tostring_raises) {
    // The issue's repro, with the access wrapped in a catch so the row
    // observes the FAULT rather than the process's exit code for an
    // unhandled exception. §28.2: an instance method call on a
    // logically-disposed instance raises DisposedAccessException.
    JitResult r = runChecked(
        "module M; class Program "
        "  public static method Main(): int "
        "    var e := new Exception(\"boom\"); "
        "    var alias := e; "
        "    var n := 1; "
        "    if n > 0 then e.Dispose(); end; "
        "    try "
        "      Console.WriteLine(alias.ToString()); "
        "      return 0; "
        // §31.2.2 / §A.6 ArmBody: a catch arm's body has three forms — an
        // expression, a statement, or a `do` … `end` block. The `do` … `end`
        // form is the one that takes MORE THAN ONE statement.
        "    catch DisposedAccessException => "
        "      do "
        "        Console.WriteLine(\"caught\"); "
        "        return 1; "
        "      end "
        "    end; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 1);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n"));
}


// ── §28.2 / §31.4: the Message field read on a disposed built-in Exception ─

BEZEL_TEST(codegen_checked_disposal_builtin_exception_10389,
           spec_28_2_builtin_exception_message_read_raises) {
    // §28.2: "or a field access through the reference" — the Message read is a
    // field access through the reference to the disposed instance, so it
    // raises DisposedAccessException too.
    JitResult r = runChecked(
        "module M; class Program "
        "  public static method Main(): int "
        "    var e := new Exception(\"boom\"); "
        "    var alias := e; "
        "    var n := 1; "
        "    if n > 0 then e.Dispose(); end; "
        "    try "
        "      Console.WriteLine(alias.Message); "
        "      return 0; "
        "    catch DisposedAccessException => "
        "      do "
        "        Console.WriteLine(\"caught\"); "
        "        return 1; "
        "      end "
        "    end; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 1);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n"));
}


// ── §22.7 / §28.2: the RUNTIME-OWNED cached TypeInitializationException ───
//
// fix-forward #10389. §22.7 requires the FIRST TypeInitializationException a
// failed static initializer raised to be cached and rethrown, the SAME
// instance, on every later access of the type. The runtime marks that instance
// RUNTIME-OWNED (bz_exc_mark_runtime_owned) so no catch-arm reclaim frees it —
// but the catch-arm reclaim still dispatched the built-in exception disposer
// (bz$exDisposeMsg), and #10389 made that disposer store the per-instance
// disposed flag. So after the FIRST catch arm the shared cached instance read
// as disposed, and the SECOND catch's `e.InnerException` raised
// DisposedAccessException in checked mode — on a program that never disposes
// anything itself. §28.2: the two modes "give identical observable behavior
// for every program that never uses a disposed instance".
//
// MEASURED (rev-m152 repro p12c_tie3.bzl) on the branch tip before the fix:
// `iter 0` / `inner static-init`, then `Unhandled exception:
// System.DisposedAccessException`, exit 70. The pre-#10389 base and this fix
// print all three iterations and exit 0.

BEZEL_TEST(codegen_checked_disposal_builtin_exception_10389,
           spec_22_7_cached_tie_rethrow_inner_not_disposed_checked) {
    JitResult r = runChecked(
        "module M; "
        "class S "
        "  public static readonly V: int := S.Boom(); "
        "  public static method Boom(): int "
        "    throw new InvalidOperationException(\"static-init\"); "
        "  end Boom; "
        "end S; "
        "class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<3 do "
        "      try "
        "        total := total + S.V; "
        "      catch "
        "        var e: TypeInitializationException => "
        "          do "
        "            Console.WriteLine(\"iter \" + i.ToString()); "
        "            Console.WriteLine(\"inner \" + (if e.InnerException <> null "
        "              then e.InnerException!.Message else \"NULL\")); "
        "          end, "
        "      end try; "
        "    end for; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("iter 0\ninner static-init\n"
                                "iter 1\ninner static-init\n"
                                "iter 2\ninner static-init\n0\n"));
}


// ── §22.7 / §28.2: a GENERIC instantiation's cached static-init fault ──────
//
// fix-forward #10389. A generic class's per-instantiation static initializer
// caches the fault it raised the same way (its own failB site marks it
// runtime-owned), and the instance is again re-raised on every access. Two
// writers of the disposed byte must both be neutral for it: the BUILT-IN
// disposer (an `InvalidOperationException`) and a USER subclass's own
// generated Dispose (`MyErr`, whose flag shares byte 64), the latter read
// through an `Exception`-typed receiver, which #10389's entry test guards.
// MEASURED on the branch tip before the fix (bezelc --checked-disposal): the
// second catch raised DisposedAccessException, exit 70, in both shapes; the
// unchecked build ran all iterations. Each row reads `CauseChain` (a guarded
// member entry) on every iteration.

BEZEL_TEST(codegen_checked_disposal_builtin_exception_10389,
           spec_22_7_generic_cached_fault_builtin_not_disposed_checked) {
    JitResult r = runChecked(
        "module M; "
        "class G<T> "
        "  public static readonly V: int := G<T>.Boom(); "
        "  public static method Boom(): int "
        "    throw new InvalidOperationException(\"generic-init\"); "
        "  end Boom; "
        "end G; "
        "class Program "
        "  public static method Main(): int "
        "    var n := 0; "
        "    for var i in 0..<50 do "
        "      try "
        "        n := n + G<int>.V; "
        "      catch "
        "        var e: Exception => "
        "          do n := n + 1 + e.CauseChain.Count; end, "
        "      end try; "
        "    end for; "
        "    Console.WriteLine(n); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("50\n"));
}

BEZEL_TEST(codegen_checked_disposal_builtin_exception_10389,
           spec_22_7_generic_cached_fault_user_subclass_not_disposed_checked) {
    JitResult r = runChecked(
        "module M; "
        "class MyErr(message: string): Exception(message) "
        "end MyErr; "
        "class G<T> "
        "  public static readonly V: int := G<T>.Boom(); "
        "  public static method Boom(): int "
        "    throw new MyErr(\"user-init\"); "
        "  end Boom; "
        "end G; "
        "class Program "
        "  public static method Main(): int "
        "    var n := 0; "
        "    for var i in 0..<50 do "
        "      try "
        "        n := n + G<int>.V; "
        "      catch "
        "        var e: Exception => "
        "          do n := n + 1 + e.CauseChain.Count; end, "
        "      end try; "
        "    end for; "
        "    Console.WriteLine(n); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("50\n"));
}
