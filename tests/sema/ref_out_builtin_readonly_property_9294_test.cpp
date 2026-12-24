// Spec-derived regression test for issue #9294
// (spec §22.3 *ref and out parameters* / §23.3 *Properties*, v0.376).
//
// THE DEFECT. A `ref`/`out` argument must be an ASSIGNABLE STORAGE LOCATION.
// §22.3 (v0.376): "A `ref` or `out` argument must be an assignable storage
// location — the §17.6 lvalue categories: a mutable local variable, a
// parameter, a writable field, an indexer slot, or a property with an
// accessible setter". §23.3 makes a `readonly` property GET-ONLY, so
// `FrozenArray<T>.Length` (stdlib §4.19: `public readonly property Length:
// int;`) is not one.
//
// The REJECTION was right; its stated REASON was false. A built-in member
// carries no `PropertySymbol` (it is typed by a registry row, not by a
// property symbol), so the sema's property arm never saw it and the
// argument fell through to codegen, whose fallback reported a CALL-SITE
// MODIFIER mismatch:
//
//   call to `Bump` has a call-site `ref`/`out` mismatch: parameter `x` is
//   `ref` — pass the argument with `ref` at the call site (§22.3 …)
//
// — advice the programmer CANNOT follow, because `ref` WAS written. The right
// reason is that the argument is not an assignable storage location (a
// read-only property).
//
// MEASURED on the base (db18c28bd): `Bump(ref f.Length)` on
// `f: FrozenArray<int>` was refused with exactly that false text; the `out`
// twin gave the same text.
//
// THE FIX. The sema routes a `ref`/`out` argument that is a built-in
// read-only property to the SAME "not an assignable storage location"
// diagnostic a user class's setter-less property already gets, so the two
// shapes of "a property with no setter" read alike. The authority for
// WHICH built-in properties are read-only is the stdlib's own declaration
// table (`common::isBuiltinReadOnlyDeclaredProperty`) — the same authority
// the `:=` / `++` write site reads, so `f.Length := 5` and
// `Bump(ref f.Length)` now answer one question the same way.
//
// Oracle: the AOT path (`runAot`) — the strict oracle (ownership,
// definite-assignment and module verification all run).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The TRUE reason: the argument is not an assignable storage location.
const char* kNoSetterNeedle =
    "argument must be a property with an accessible setter — this property "
    "has no setter (§22.3 / §23.3)";

// The FALSE reason the base reported: a call-site MODIFIER mismatch, which
// the programmer cannot fix (the modifier was written).
const char* kFalseMismatchNeedle = "call-site `ref`/`out` mismatch";

}  // namespace

// ===========================================================================
// REJECT rows — each of these is REFUSED on the base WITH THE FALSE TEXT, so
// each is RED without the fix (the true text is absent there).
// ===========================================================================

// The issue's own repro: `ref f.Length` on a `FrozenArray<T>`.
BEZEL_TEST(ref_out_builtin_readonly_property_9294,
           frozen_array_length_ref_reports_assignable_location_spec_22_3) {
    auto r = runAot(
        "module P; import System; import System.Collections.Generic; "
        "public class Program "
        "  public static method Bump(ref x: int) x := x + 1; end Bump; "
        "  public static method Main(): int "
        "    var s := new Array<int>(); s.Add(7); "
        "    using var f := FrozenArray<int>.From(s); "
        "    Bump(ref f.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoSetterNeedle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kFalseMismatchNeedle));
}

// The `out` twin of the same shape.
BEZEL_TEST(ref_out_builtin_readonly_property_9294,
           frozen_array_length_out_reports_assignable_location_spec_22_3) {
    auto r = runAot(
        "module P; import System; import System.Collections.Generic; "
        "public class Program "
        "  public static method Put(out x: int) x := 5; end Put; "
        "  public static method Main(): int "
        "    var s := new Array<int>(); s.Add(7); "
        "    using var f := FrozenArray<int>.From(s); "
        "    Put(out f.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoSetterNeedle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kFalseMismatchNeedle));
}

// The same shape on the §9.6 `string` primitive's read-only `Length` — a
// built-in NAMED property with no registry row, recognised by its
// PrimitiveType.
BEZEL_TEST(ref_out_builtin_readonly_property_9294,
           string_length_ref_reports_assignable_location_spec_22_3) {
    auto r = runAot(
        "module P; import System; "
        "public class Program "
        "  public static method Bump(ref x: int) x := x + 1; end Bump; "
        "  public static method Main(): int "
        "    var s := \"hello\"; "
        "    Bump(ref s.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoSetterNeedle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kFalseMismatchNeedle));
}

// The same shape on a built-in read-only property of a collection
// (`Array<T>.Count`, stdlib §4.4: `public pure readonly property Count:
// int;`).
BEZEL_TEST(ref_out_builtin_readonly_property_9294,
           array_count_ref_reports_assignable_location_spec_22_3) {
    auto r = runAot(
        "module P; import System; import System.Collections.Generic; "
        "public class Program "
        "  public static method Bump(ref x: int) x := x + 1; end Bump; "
        "  public static method Main(): int "
        "    var a := new Array<int>(); a.Add(7); "
        "    Bump(ref a.Count); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoSetterNeedle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kFalseMismatchNeedle));
}

// ===========================================================================
// BOUNDARY controls — these PASS both before AND after the fix (at most two
// per suite).
// ===========================================================================

// A USER class's setter-less property keeps the message it always had — the
// fix re-routes the BUILT-IN read-only properties to it, and does not change
// the user-declared path.
BEZEL_TEST(ref_out_builtin_readonly_property_9294,
           user_readonly_property_ref_keeps_its_message_spec_22_3) {
    auto r = runAot(
        "module P; import System; "
        "public class C "
        "  public property RO: int => 7; "
        "end C; "
        "public class Program "
        "  public static method Put(out x: int) x := 5; end Put; "
        "  public static method Main(): int "
        "    using var c := new C(); "
        "    Put(out c.RO); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoSetterNeedle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kFalseMismatchNeedle));
}

// A WRITABLE property is still an assignable storage location and is still
// admitted (§22.3) — the fix narrows nothing that was admitted.
BEZEL_TEST(ref_out_builtin_readonly_property_9294,
           writable_property_ref_still_admitted_spec_22_3) {
    auto r = runAot(
        "module P; import System; "
        "public class C "
        "  public V: int; "
        "  public property RW: int "
        "    get => do return this.V; end; "
        "    set(value) => do this.V := value; end; "
        "  end RW; "
        "  public constructor() this.V := 1; end constructor; "
        "end C; "
        "public class Program "
        "  public static method Bump(ref x: int) x := x + 1; end Bump; "
        "  public static method Main(): int "
        "    using var c := new C(); "
        "    Bump(ref c.RW); "
        "    Console.WriteLine(c.V); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}
