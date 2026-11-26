// Codegen — an `Object` local REASSIGNED from a `for var s in arr` LOOP
// VARIABLE took no reference of its own: the ARRAY's own release (its
// `Clear()`, its disposal) freed the string under the slot — and under any
// field the slot was stored into. §28.9 (Runtime-managed types), §16.5 (the
// `for` statement), §28.3 (a storage read LENDS), v0.360.
//
// THE DEFECT (issue #8695). `Emitter::isObjectStringSource` classifies the
// SOURCE of an `Object`-slot reassignment: it is the ONE predicate that says
// "this value is a string, so the slot owes a reference of its own". For an
// IDENTIFIER it read the source's declaration through the shared
// `localDeclInitView`, which answers for a `var` / `const` LOCAL declaration.
// Sema anchors a FOR-LOOP VARIABLE's symbol on the `ForStmt` (§16.5:
// `lsym->decl = fs`), so the view is all-null for it and the predicate
// answered "not a string source" — although the variable's type IS the
// element type.
//
// The array OWNS its element (§28.3: a storage read LENDS), so the loop
// variable is a LENT source: the string under it belongs to the array, and
// the array's `Clear()` / disposal frees it. The reassignment stored the
// element's raw pointer into the `Object` slot, and the slot — or any field
// it was stored into — then read a freed string.
//
// MEASURED on the pre-fix build (r30-c1 09c810252), `--sanitize=address`,
// 200 iterations: heap-use-after-free (the issue's own repro, the row below).
//
// THE FIX (§28.9, v0.360). The predicate admits the loop variable as a
// string source, so the reassignment RETAINS the element's string into the
// slot — exactly as the bind-time path does for `var o: Object := s;`
// (#2900 / #8307), whose source-side fallback already admitted it. The
// reference is dropped again where the slot's own scope-end release is armed
// (the escape walk proved the alias never escapes); an alias that ESCAPES
// into a field keeps its reference — the documented residual LEAK of a
// string behind an `Object` erasure (#5059, #8459), never a dangling read.
//
// The heap-store row runs on `runAotCheckedLenient` (ASan armed, LSan off):
// the field's documented +1 leak is not this row's subject. The leak-checked
// row runs on `runAotChecked`. Every row asserts
// `!checkedToolchainSkipped(r)` before any guard that could absorb the
// skip.

#include <string>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// The defect is a REFCOUNT defect: one iteration can hide it, 200 cannot.
constexpr int kIterations = 200;

// Sum over i in 0..199 of ("s" + i).Length: 10 * 2 + 90 * 3 + 100 * 4.
const char* kLengthTotal = "690\n";

const char* kDecls =
    "public class Holder "
    "  public O: Object := \"\"; "
    "  public owned Arr: Array<string> := new Array<string>(); "
    // The issue's own shape: an `Object` local REASSIGNED from the `for` LOOP
    // VARIABLE, then stored into the field AFTER the array was cleared.
    "  public method Keep(x: string) "
    "    this.Arr.Add(x); "
    "    var o: Object := \"\"; "
    "    for var s in this.Arr do o := s; end; "
    "    this.Arr.Clear(); "
    "    this.O := o; "
    "  end Keep; "
    // The read-only twin: the alias is only READ inside the method, so the
    // slot's own reference IS released at scope end.
    "  public method ReadOnly(x: string): int "
    "    this.Arr.Add(x); "
    "    var o: Object := \"\"; "
    "    for var s in this.Arr do o := s; end; "
    "    return o.ToString().Length; "
    "  end ReadOnly; "
    "end Holder; "
    "public class Make "
    "  public static method Str(n: int): string => \"s\" + n.ToString(); "
    "end Make; ";

// `body` runs once per iteration with `h` (a fresh Holder) and `i` in scope;
// the program prints `total`.
std::string program(const std::string& body) {
    return std::string("module M; ") + kDecls +
           "public class Program "
           "  public static method Main(): int "
           "    var i := 0; var total := 0; "
           "    while i < " + std::to_string(kIterations) + " do "
           "      var h := new Holder(); "
           + body +
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(total); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

// ASan armed, LSan off: ran, exit 0, exact stdout. A use-after-free, double
// free or over-release fails the row; the field's documented +1 leak does not.
void expectNoUseAfterFree(const std::string& src, const std::string& expected) {
    JitResult r = runAotCheckedLenient(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// ASan AND LSan armed: ran, exit 0, exact stdout, nothing leaked.
void expectCleanRun(const std::string& src, const std::string& expected) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE (#8695).
// ===========================================================================

// The issue's repro: an `Object` local REASSIGNED from the `for var s in
// this.Arr` LOOP VARIABLE, stored into the field after the array was
// cleared, and read back after the method returned. MEASURED
// heap-use-after-free on the pre-fix build.
BEZEL_TEST(object_string_foreach_source_retain_8695,
           issue_foreach_loop_variable_object_local_stored_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.Keep(x); end; "
                "      var junk := Make.Str(99999); "
                "      total := total + h.O.ToString().Length + "
                "junk.Length - junk.Length; "),
        kLengthTotal);
}

// ===========================================================================
// CONTROL — leak-checked.
// ===========================================================================

// BOUNDARY CONTROL (base-green, kept: an rc leak check a corpus case cannot
// express). The same loop-variable alias, but the alias is only READ inside
// the method, so the slot's own reference IS released at scope end and
// nothing leaks. Goes RED under the wrong fix `retain at the reassignment
// and never release the slot's own reference` (one string per iteration
// would leak: MEASURED 7290 B / 400 allocs).
BEZEL_TEST(object_string_foreach_source_retain_8695,
           control_foreach_loop_variable_object_local_read_only_spec_28_9) {
    expectCleanRun(
        program("      do var x := Make.Str(i); "
                "total := total + h.ReadOnly(x); end; "),
        kLengthTotal);
}
