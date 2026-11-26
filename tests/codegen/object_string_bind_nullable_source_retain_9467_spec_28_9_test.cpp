// Codegen — an `Object` local BOUND from a nullable `string?` source took no
// reference of its own: the SOURCE's own release (the CALLER's, for a
// parameter) freed the string under the slot — and under any field the slot
// was stored into. §28.9 (Runtime-managed types), §7.4 (flow narrowing of a
// nullable value), §17.8 (the null-forgiving operator), v0.360.
//
// THE DEFECT (issue #9467). The BIND spelling `var o: Object := x;` over a
// `string?` source was not admitted as a string-aliased slot by
// `Emitter::collectObjectStringReleaseEligible` — the bind-time candidate
// scan that answers "this slot holds a string, so the slot owes a reference
// of its own". Its source test required a NON-NULLABLE `string`:
//
//   * the "source that is not a `var` / `const` local" fallback (the #8514
//     widening) — `if (!st || st->nullable || …) return;` — so a `string?`
//     PARAMETER, a `string?` FIELD read, a `string?` capture and a `string?`
//     expression were all rejected;
//   * the `var` / `const` local source — `if (!srcTy || srcTy->nullable)
//     return;` — so a `string?`-declared local was rejected too.
//
// So the store was raw: the source's own release (for a parameter, the
// CALLER's, after the call) freed the string under the slot, and under any
// field the alias had been stored into.
//
// MEASURED on the pre-fix build (r30-c1 515a07446), `--sanitize=address`,
// 200 iterations: heap-use-after-free for every spelling below.
//
// THE FIX (§28.9 / §7.4, v0.360). The source's NULLABILITY is not part of
// that test. §28.9 makes `string` runtime-managed — "the type's lifetime is
// managed by the runtime without user involvement" — so a slot that holds a
// string must hold a reference of its own. The value is a string or `null`,
// and the runtime's `bz_string_retain` / `bz_string_release` are BOTH
// null-safe (`if (!s) return;`; the runtime's own comment: "null is a no-op
// for both (a nullable `string?` slot may hold null)"), so the retain is
// sound on either value, and a literal is a sentinel both calls ignore.
//
// The narrowing is deliberately NOT relied upon: the compiler still admits an
// un-narrowed `string?` at an `Object` target (the open spec-question #6225;
// #8475's fix deliberately excludes a boxing target), so a narrowing-only
// rule would miss this same defect — exactly the reasoning the #8696 fix
// applied to the REASSIGNMENT twin, which widened the ONE predicate that
// answers the same question (`Emitter::isObjectStringSource`).
//
// The reference is dropped again where the slot's own scope-end release is
// armed (the escape walk proved the alias never escapes); an alias that
// ESCAPES into a field keeps its reference — the documented residual LEAK of
// a string behind an `Object` erasure (#5059, #8459), never a dangling read.
// That is the same trade the sibling `!` spelling (#8514) and the
// REASSIGNMENT twin (#8696) already make, so the two spellings now agree.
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

const char* kDecls =
    "public class Holder "
    "  public O: Object := \"\"; "
    "  public S: string? := null; "
    "  public owned A: Array<Object> := new Array<Object>(); "
    // (1) the issue's own shape: the source is a `string?` PARAMETER.
    "  public method BindParam(x: string?) "
    "    var o: Object := x; "
    "    this.O := o; "
    "  end BindParam; "
    // (2) the source is a `string?` FIELD read, and the field is stored over
    //     before the alias escapes — the field's own release would free the
    //     string under the slot.
    "  public method BindField(x: string?) "
    "    this.S := x; "
    "    var o: Object := this.S; "
    "    this.S := null; "
    "    this.O := o; "
    "  end BindField; "
    // (3) the source is a flow-narrowed `string?` (§7.4: `if x <> null
    //     then`). The narrowing is NOT relied upon by the fix.
    "  public method BindNarrowed(x: string?) "
    "    if x <> null then "
    "      var o: Object := x; "
    "      this.O := o; "
    "    end; "
    "  end BindNarrowed; "
    // (4) the alias is RETURNED to the caller, whose local holds the
    //     returned Object.
    "  public method BindReturn(x: string?): Object "
    "    var o: Object := x; "
    "    return o; "
    "  end BindReturn; "
    // (5) the alias is put into an `Array<Object>` (the `List<Object>` shape
    //     the issue names — `List<T>` is a reserved name, `Array<T>` is the
    //     resizable form).
    "  public method BindArray(x: string?) "
    "    var o: Object := x; "
    "    this.A.Add(o); "
    "  end BindArray; "
    // (6) the source is a `string?` LOCAL, and the alias is only READ inside
    //     the method: the slot's own reference IS released at scope end, so
    //     the SOURCE's reference must be released too.
    "  public method ReadLocal(x: string?): int "
    "    var s: string? := x; "
    "    var o: Object := s; "
    "    return o.ToString().Length; "
    "  end ReadLocal; "
    // The read-only twin of (1): the alias is only READ inside the method, so
    // the slot's own reference IS released at scope end and nothing leaks.
    "  public method ReadParam(x: string?): int "
    "    var o: Object := x; "
    "    return o.ToString().Length; "
    "  end ReadParam; "
    "end Holder; "
    "public class Make "
    "  public static method Str(n: int): string => \"s\" + n.ToString(); "
    "end Make; ";

// `body` runs once per iteration with `h` (a fresh Holder) and `i` in scope;
// the program prints `total`. `ob` is the caller's slot for a RETURNED
// alias — it outlives the source's scope, so the read that follows the
// `do` block is the read that sees the dangling pointer.
std::string program(const std::string& body) {
    return std::string("module M; ") + kDecls +
           "public class Program "
           "  public static method Main(): int "
           "    var i := 0; var total := 0; "
           "    var ob: Object := \"\"; "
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
// THE ISSUE'S OWN SHAPES (#9467).
// ===========================================================================

// The issue's repro: an `Object` local BOUND from a `string?` PARAMETER,
// then stored into the field and read back after the caller released its
// argument. MEASURED heap-use-after-free on the pre-fix build.
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           issue_object_bind_from_nullable_param_object_local_stored_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.BindParam(x); end; "
                "      var junk := Make.Str(99999); "
                "      total := total + h.O.ToString().Length + "
                "junk.Length - junk.Length; "),
        kLengthTotal);
}

// The same shape with a `string?` FIELD source, stored over before the alias
// escapes.
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           issue_object_bind_from_nullable_field_object_local_stored_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.BindField(x); end; "
                "      var junk := Make.Str(99999); "
                "      total := total + h.O.ToString().Length + "
                "junk.Length - junk.Length; "),
        kLengthTotal);
}

// The same shape with a flow-narrowed `string?` source (§7.4).
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           issue_object_bind_from_narrowed_nullable_param_object_local_stored_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.BindNarrowed(x); end; "
                "      var junk := Make.Str(99999); "
                "      total := total + h.O.ToString().Length + "
                "junk.Length - junk.Length; "),
        kLengthTotal);
}

// The same shape with the alias RETURNED to the caller and read after the
// caller's argument was released.
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           issue_object_bind_from_nullable_param_object_local_returned_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); ob := h.BindReturn(x); end; "
                "      total := total + ob.ToString().Length; "),
        kLengthTotal);
}

// The same shape with the alias put into an `Array<Object>`.
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           issue_object_bind_from_nullable_param_object_local_in_array_spec_28_9) {
    expectNoUseAfterFree(
        program("      do var x := Make.Str(i); h.BindArray(x); end; "
                "      total := total + h.A[0].ToString().Length; "),
        kLengthTotal);
}

// The same shape with a `string?` LOCAL source and the alias only READ
// inside the method. The slot's own reference is released at scope end, so
// the SOURCE's reference must be released too: on the pre-fix build the alias
// was not admitted, so the escape walk read the source as ESCAPING, the
// source's scope-end release was suppressed, and one string leaked per
// iteration (MEASURED 7290 B / 400 allocations over 200 iterations).
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           issue_object_bind_from_nullable_local_object_local_read_only_spec_28_9) {
    expectCleanRun(
        program("      do var x := Make.Str(i); "
                "total := total + h.ReadLocal(x); end; "),
        kLengthTotal);
}

// ===========================================================================
// CONTROLS — leak-checked.
// ===========================================================================

// BOUNDARY CONTROL (base-green, kept: an rc leak check a corpus case cannot
// express). The alias is only READ inside the method, so the slot's own
// reference IS released at scope end and nothing leaks. Goes RED under the
// wrong fix `retain at the bind and never release the slot's own reference`
// (one string per iteration would leak: MEASURED 7290 B / 400 allocs).
BEZEL_TEST(object_string_bind_nullable_source_retain_9467,
           control_object_bind_from_nullable_param_object_local_read_only_spec_28_9) {
    expectCleanRun(
        program("      do var x := Make.Str(i); "
                "total := total + h.ReadParam(x); end; "),
        kLengthTotal);
}
