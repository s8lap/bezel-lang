// #11298 (§11.2 clause 1 / §12.1 / §22.3 *Exact referent type*, v0.377):
// the nullability widening of a parameter type is a BY-VALUE parameter's —
// a `ref`, `out` or `out owned` parameter's type matches the interface's
// (or the overridden member's) EXACTLY.
//
// THE DEFECT. §11.2 admits ONE widening: an implementation (or an override)
// may declare a parameter as `T?` where the interface (or the base member)
// declares `T`. The rule says the widening "is a by-value parameter's
// (unmodified, `owned` or `scoped`): a `ref`, `out` or `out owned`
// parameter's type matches the interface's exactly, because the parameter
// aliases the caller's location (§22.3's *Exact referent type*) and the
// implementation writes it as well as reads it — `ref x: Dog?` where the
// interface declares `ref x: Dog` could store `null` into a caller's
// non-nullable `Dog` variable".
//
// The compiler applied the widening at a by-ref position anyway:
//
//   * the §11.2 interface-implementation comparison
//     (`IfaceMemberTypeCompare::parameterTypesMatch`) had NO by-ref arm at
//     all — it admitted the widening for a `ref` / `out` / `out owned`
//     parameter of a REFERENCE type (the hole the issue reports) and of a
//     VALUE type (the ABI half of the same hole);
//   * the §12.1 override comparison (`Resolver::overrideParamTypeMatches`)
//     DID have a by-ref arm, but it was an ABI arm only: it declined the
//     widening for a VALUE-typed by-ref parameter and admitted it for a
//     REFERENCE-typed one — so `override method F(ref x: Dog?)` over
//     `virtual method F(ref x: Dog)` was accepted, and the vtable slot
//     received a nullable pointer the caller reads as a non-nullable one.
//
// The consequence is not a diagnostic but a MEMORY ERROR: the issue's own
// repro compiles clean and then stores `null` into the caller's non-nullable
// `Dog` variable, and the caller reads `b.N` out of it — a segmentation
// fault. The fix refuses the widening at a by-ref position, at BOTH
// boundaries, and the refusal carries its own wording (the axis word
// "parameter types" does not say that the widening is what was refused).
//
// ORACLE. `runAot` — the strict AOT path. Every row asserts that the
// program was REFUSED at a real source location and that the diagnostic
// names the by-ref rule.
//
// The base-green ADMITTING TWINS — the by-value widening, the exact by-ref
// match, the reverse narrowing — are in the lane's `corpus-candidates/`
// directory, because a program that is green on both arms is not a gtest
// row (lane contract §7).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The oracle for a REFUSED program: it did not run, it was refused at a real
// source location (never a crash, a timeout or a sanitizer report), and the
// diagnostic names the by-ref rule the row is about.
void expectRefusedByRef(const bezel::test::JitResult& r, const char* message) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, message));
}

// The interface half of the defect: the interface declares `ref x: Dog`, the
// implementing class declares `ref x: Dog?`.
std::string ifaceProgram() {
    return "module M11298;\n"
           "public class Dog\n"
           "  public N: int := 7;\n"
           "end Dog;\n"
           "public interface I\n"
           "  method F(ref x: Dog);\n"
           "end I;\n"
           "public class C: I\n"
           "  public method F(ref x: Dog?) end F;\n"
           "end C;\n"
           "public class P\n"
           "  public static method Main(): int\n"
           "    return 0;\n"
           "  end Main;\n"
           "end P;\n";
}

// The override half: the base member is `virtual method F(ref x: Dog)`, the
// override declares `ref x: Dog?`.
std::string overrideProgram() {
    return "module M11298OV;\n"
           "public class Dog\n"
           "  public N: int := 7;\n"
           "end Dog;\n"
           "public class B\n"
           "  public virtual method F(ref x: Dog) end F;\n"
           "end B;\n"
           "public class D: B\n"
           "  public override method F(ref x: Dog?) end F;\n"
           "end D;\n"
           "public class P\n"
           "  public static method Main(): int\n"
           "    return 0;\n"
           "  end Main;\n"
           "end P;\n";
}

// The `out` half of the §11.2 clause: an `out` parameter's type matches the
// interface's exactly too. The parameter is a VALUE type here, so the
// interface half of the defect is visible on its own: the §12.1 override
// comparison already declined a value-typed by-ref widening (its ABI arm),
// while the §11.2 interface comparison had none.
std::string ifaceOutProgram() {
    return "module M11298OUT;\n"
           "public interface I\n"
           "  method F(out x: int);\n"
           "end I;\n"
           "public class C: I\n"
           "  public method F(out x: int?)\n"
           "    x := null;\n"
           "  end F;\n"
           "end C;\n"
           "public class P\n"
           "  public static method Main(): int\n"
           "    return 0;\n"
           "  end Main;\n"
           "end P;\n";
}

}  // namespace

// ===========================================================================
// §11.2 clause 1 — the interface-implementation boundary.
// ===========================================================================

// The interface declares `ref x: Dog`; the implementing class declares
// `ref x: Dog?`. §11.2 clause 1: "a `ref`, `out` or `out owned` parameter's
// type matches the interface's exactly".
//
// On the base this program COMPILED CLEAN (rc=0) — the widening was
// admitted at a by-ref position, which is the hole #11298 reports.
BEZEL_TEST(sema_ref_param_nullability_widening_11298,
           interface_ref_parameter_nullability_widening_is_rejected) {
    auto r = runAot(ifaceProgram());
    expectRefusedByRef(r,
                        "a `ref` parameter's type must match the interface's "
                        "exactly");
}

// ===========================================================================
// §12.1 — the override boundary.
// ===========================================================================

// The base member declares `ref x: Dog`; the override declares
// `ref x: Dog?`. §12.1: the widening is "limited as §11.2 limits it, to a
// by-value parameter: a `ref`, `out` or `out owned` parameter's type matches
// the overridden member's exactly".
//
// On the base this program COMPILED CLEAN (rc=0) — the override comparison's
// by-ref arm was an ABI arm only, and a REFERENCE-typed by-ref parameter
// passed it.
BEZEL_TEST(sema_ref_param_nullability_widening_11298,
           override_ref_parameter_nullability_widening_is_rejected) {
    auto r = runAot(overrideProgram());
    expectRefusedByRef(r,
                        "a `ref` parameter's type must match the base "
                        "member's exactly");
}

// ===========================================================================
// §11.2 clause 1 — the `out` position, and the value-typed half.
// ===========================================================================

// The interface declares `out x: int`; the implementing class declares
// `out x: int?`. §11.2 clause 1 names `out` beside `ref` and `out owned`.
//
// On the base this program COMPILED CLEAN (rc=0): the §11.2 comparison had
// no by-ref arm at all, so even a VALUE-typed `out` parameter widened.
BEZEL_TEST(sema_ref_param_nullability_widening_11298,
           interface_out_parameter_nullability_widening_is_rejected) {
    auto r = runAot(ifaceOutProgram());
    expectRefusedByRef(r,
                        "a `out` parameter's type must match the interface's "
                        "exactly");
}
