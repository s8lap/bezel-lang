// Regression tests for the §31.4 EXCEPTION SURFACE on a catch-arm binding
// whose type is the built-in `Exception` (issue #8415).
//
// WHAT THE SPEC SAYS (v0.376, §31.4):
//
//   "`public class Exception … public readonly property Message: string;
//   public readonly property StackTrace: string; …`" — and §31.2.1
//   (v0.376) makes a catch-arm binding over an interface bind at `Exception`,
//   so the binding carries that surface.
//
// THE DEFECT: a binding whose static type is the built-in `Exception` — which
// is what §31.2.1's nearest-common-base rule mints when the listed types
// share nothing more specific, and what §31.2.1's *Interface arm types* rule
// mints for an interface arm — carries a TypeRef with NO AST node (sema's
// `ExprTC::builtinAncestorTypeRef` mints a headless one, named only by its
// `importedName`). The codegen predicate that recognises "this receiver is a
// built-in exception" (`Emitter::isBuiltinExceptionTypeRef`) read the name
// from the AST node alone, so it did not recognise the headless ref — and
// §31.4's own surface (`StackTrace`, `CauseChain`) fell through to the
// ordinary member-access path and read a vtable slot that does not exist.
//
// MEASURED on the base (r30-c1 @ 8872d9a69): a SIGSEGV (exit 139) on
//
//   catch var ex: ArgumentException | InvalidOperationException =>
//     Console.WriteLine(ex.StackTrace)
//
// — the shape §31.2.1's nearest-common-base rule has always produced (the
// rule's own fallback is "for alternatives sharing nothing more specific, it
// is `Exception`"). `Message` was unaffected (its reader recognises any
// declaration-less Named receiver); `StackTrace` was not.
//
// The fix reads the name from the `importedName` when there is no AST node,
// so a TypeRef that NAMES a built-in exception is a built-in exception
// receiver whichever of the two name carriers it wears.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// Compile under the checked (ASan) oracle, expect no ERROR, and assert the
// program RUNS and prints `out`.
void expectRuns(const std::string& prog, const char* out) {
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(out));
}

}  // namespace

// The §31.4 surface on a binding whose type is the built-in `Exception`:
// `StackTrace` is the "" stub (§31.4: "formatted; \"\" when unavailable" —
// the compiler formats no stack traces, design rationale §11.10).
//
// On the base this SEGFAULTED (exit 139): the reader did not recognise the
// headless `Exception` TypeRef as a built-in exception receiver.
BEZEL_TEST(catch_arm_exception_surface_8415,
           ncb_exception_binding_reads_stacktrace_spec_31_4) {
    expectRuns("module M; "
               "public class C "
               "  public static method Main(): int "
               "    try "
               "      throw new ArgumentException(\"boom\"); "
               "    catch "
               "      var ex: ArgumentException | InvalidOperationException => do "
               "        Console.WriteLine($\"stack = [{ex.StackTrace}]\"); "
               "      end, "
               "    end try; "
               "    return 0; "
               "  end Main; "
               "end C;",
               "stack = []\n");
}

// The same surface on the §31.2.1 *Interface arm types* binding — the shape
// issue #8415 turns on. On the base the program was REFUSED ("no member
// `StackTrace` on interface `IFailure`"), because the binding was typed at
// the interface.
BEZEL_TEST(catch_arm_exception_surface_8415,
           interface_arm_binding_reads_stacktrace_spec_31_4) {
    expectRuns("module M; "
               "public interface IFailure end IFailure; "
               "public class BadInput: Exception, IFailure "
               "  public constructor(msg: string) base(msg); end constructor; "
               "end BadInput; "
               "public class C "
               "  public static method Main(): int "
               "    try "
               "      throw new BadInput(\"bad digits\"); "
               "    catch "
               "      var f: IFailure => do "
               "        Console.WriteLine($\"stack = [{f.StackTrace}]\"); "
               "      end, "
               "    end try; "
               "    return 0; "
               "  end Main; "
               "end C;",
               "stack = []\n");
}
