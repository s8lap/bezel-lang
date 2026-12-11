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
