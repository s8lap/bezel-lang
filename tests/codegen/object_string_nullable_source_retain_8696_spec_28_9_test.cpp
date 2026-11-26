// Codegen — an `Object` local REASSIGNED from `x!` or from a flow-narrowed
// `string?` took no reference of its own: the SOURCE's own release (the
// CALLER's, for a parameter) freed the string under the slot — and under any
// field the slot was stored into. §28.9 (Runtime-managed types), §17.8 (the
// null-forgiving operator), §7.4 (member access on nullable values), v0.360.
//
// THE DEFECT (issue #8696). #8514 admits the BIND spelling
// `var o: Object := x!;` as a string-aliased slot: it retains at bind and
// releases at scope end when the alias never escapes, so the source keeps
// its own reference and its own scope-end release. The REASSIGNMENT
// spellings were not admitted. `Emitter::isObjectStringSource` — the ONE
// predicate that says "this value is a string, so the slot owes a reference
// of its own" — rejected them:
//
//   * `x!` is a `PostfixBangExpr`, not the bare identifier the predicate
//     dispatches on. §17.8: `x!` "asserts that `x` is non-null" and
//     "preserves ownership … it does not move, copy, or borrow beyond what
//     reading `x` already does", so the slot holds the source's OWN pointer
//     — the very pointer a bare read of `x` names.
//   * a `string?` source was rejected outright (the predicate required a
//     NON-NULLABLE `string`). The value is a string or `null`, and the
//     runtime's `bz_string_retain` / `bz_string_release` are null-safe, so
//     the retain is sound whether or not §7.4 narrowed the read.
//
// So the store was raw: the source's own release (for a parameter, the
// CALLER's, after the call) freed the string under the slot, and under any
// field the alias had been stored into.
//
// MEASURED on the pre-fix build (r30-c1 09c810252), `--sanitize=address`,
// 200 iterations: heap-use-after-free for both spellings (the rows below).
//
// THE FIX (§28.9 / §17.8, v0.360). The predicate unwraps the §17.8
// null-forgiving run to the source it names — the same unwrap
// `collectObjectStringReleaseEligible`'s #8514 bind arm does — and admits a
// nullable `string` source, so the reassignment RETAINS the string into the
// slot. The reference is dropped again where the slot's own scope-end
// release is armed (the escape walk proved the alias never escapes); an
// alias that ESCAPES into a field keeps its reference — the documented
// residual LEAK of a string behind an `Object` erasure (#5059, #8459), never
// a dangling read.
//
// The heap-store rows run on `runAotCheckedLenient` (ASan armed, LSan off):
// the field's documented +1 leak is not these rows' subject. The
// leak-checked rows run on `runAotChecked`. Every row asserts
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
// Two reads of the same strings per iteration.
const char* kLengthTotal2 = "1380\n";

const char* kDecls =
    "public class Holder "
    "  public O: Object := \"\"; "
    // The issue's own shape (1): the source is `x!` — §17.8's
    // null-forgiving operator over a `string?` parameter.
    "  public method BangKeep(x: string?) "
    "    var o: Object := \"\"; "
    "    o := x!; "
    "    this.O := o; "
    "  end BangKeep; "
    // The issue's own shape (2): the source is a flow-narrowed `string?`
    // (§7.4: `if x <> null then`).
    "  public method NarrowedKeep(x: string?) "
    "    var o: Object := \"\"; "
    "    if x <> null then o := x; end; "
    "    this.O := o; "
    "  end NarrowedKeep; "
    // The read-only twins: the alias is only READ inside the method, so the
    // slot's own reference IS released at scope end.
    "  public method BangRead(x: string?): int "
    "    var o: Object := \"\"; "
    "    o := x!; "
    "    return o.ToString().Length; "
    "  end BangRead; "
    "  public method NarrowedRead(x: string?): int "
    "    var o: Object := \"\"; "
    "    if x <> null then o := x; end; "
    "    return o.ToString().Length; "
    "  end NarrowedRead; "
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
// THE ISSUE'S OWN SHAPES (#8696).
// ===========================================================================

// The issue's repro (1): an `Object` local REASSIGNED from `x!` — a
// `string?` parameter — then stored into the field and read back after the
// caller released its argument. MEASURED heap-use-after-free on the pre-fix
// build.
BEZEL_TEST(object_string_nullable_source_retain_8696,
           issue_reassign_from_bang_object_local_stored_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.BangKeep(x); end; "
                "      var junk := Make.Str(99999); "
                "      total := total + h.O.ToString().Length + "
                "junk.Length - junk.Length; "),
        kLengthTotal);
}

// The issue's repro (2): the same, with a flow-narrowed `string?` source
// (`if x <> null then o := x; end;`). MEASURED heap-use-after-free on the
// pre-fix build.
BEZEL_TEST(object_string_nullable_source_retain_8696,
           issue_reassign_from_narrowed_nullable_object_local_stored_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.NarrowedKeep(x); end; "
                "      var junk := Make.Str(99999); "
                "      total := total + h.O.ToString().Length + "
                "junk.Length - junk.Length; "),
        kLengthTotal);
}

// ===========================================================================
// CONTROLS — leak-checked.
// ===========================================================================

// BOUNDARY CONTROL (base-green, kept: an rc leak check a corpus case cannot
// express). The `x!` alias, but the alias is only READ inside the method, so
// the slot's own reference IS released at scope end and nothing leaks. Goes
// RED under the wrong fix `retain at the reassignment and never release the
// slot's own reference` (one string per iteration would leak: MEASURED
// 7290 B / 400 allocs).
BEZEL_TEST(object_string_nullable_source_retain_8696,
           control_reassign_from_bang_object_local_read_only_spec_28_9) {
    expectCleanRun(
        program("      do var x := Make.Str(i); "
                "total := total + h.BangRead(x); end; "),
        kLengthTotal);
}

// BOUNDARY CONTROL (base-green, kept: the same leak check for the narrowed
// `string?` spelling — a corpus case cannot express an rc leak check over a
// loop).
BEZEL_TEST(object_string_nullable_source_retain_8696,
           control_reassign_from_narrowed_nullable_object_local_read_only_spec_28_9) {
    expectCleanRun(
        program("      do var x := Make.Str(i); "
                "total := total + h.NarrowedRead(x); end; "),
        kLengthTotal);
}
