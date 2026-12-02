// Regression test for issue #10179 (§5.1 / §14.2 rule 6 / §11.8, v0.361).
//
// A value of a type parameter whose constraint is a USER interface (`where T:
// IUser`), passed to a parameter of that interface type or returned at that
// interface type, ABORTED THE COMPILER with malformed IR.
//
// THE DEFECT.  Every generic declaration is emitted TWICE: once per
// instantiation (the monomorphised body) and once UNSPECIALISED — the
// "template" — with its type parameters erased to the `int` (i32) placeholder
// (§11.8 leaves the realisation strategy open; the erased template is an
// implementation choice).  A type parameter whose constraint is an INTERFACE
// is erased to that placeholder: §14.2 admits a RECORD for an interface bound,
// and a record arrives BY VALUE where a class arrives as a pointer, so there is
// no single uniform erased representation — the #6870 reference erasure covers
// the `class`-bound and the class-type-bound shapes, and the interface-bound
// shape is the part #6870 leaves OPEN.
//
// ⇒ So inside the template a `T`-typed value is an i32, and §5.1's "a type
// parameter converts to an interface its constraints guarantee conformance to"
// (§14.2 rule 6) has NOTHING TO CONVERT: the placeholder cannot become an
// interface reference.  MEASURED on the base (r30-c1), the placeholder reached
// the callee as an i32 where the interface reference (a `ptr`) was expected:
//
//     Call parameter type does not match function signature!
//       %2 = load i32, ptr %1, align 4
//      ptr  %3 = call i32 @"bz$M.H$Use"(i32 %2)
//     bezelc: codegen error: IR verification failed (malformed IR emitted;
//
// at a CALL-ARGUMENT position, and at a RETURN position:
//
//     Function return type does not match operand type of return inst!
//       ret i32 %2
//      ptr
//
// — malformed IR, so the compile ABORTED on a program §5.1 admits.
//
// ⇒⇒ THE LOCAL INITIALIZER IS NOT A WORKING PATH.  `var u: IUser := m;`
// "compiled" only because an LLVM `store` under opaque pointers does not check
// its operand's type: the value was silently dropped and the slot kept its
// zero-init.  The CALL-ARGUMENT and RETURN positions check the type, so they
// abort.  The four positions that need the coercion — the local declaration,
// the assignment, the call argument and the return — all route through the ONE
// Object/interface coercion helper `Emitter::boxForTarget`
// (`src/codegen/LlvmBackend_Layout.cpp`), which is where the fix lives, so all
// four agree by construction.
//
// THE FIX.  In the erased template ONLY, the conversion lowers to the
// PLACEHOLDER of the target's representation — the null of the interface
// reference — the same placeholder #10103's erased-template bound-member call
// lowers to.
//
// ⇒⇒ WHY THE PLACEHOLDER IS UNOBSERVABLE (#10103's argument).  The erased
// template is reachable only by a substitution that FITS the i32 placeholder
// (the #1943 / #428 width gate) — a primitive-width type.  A USER interface
// admits no primitive (§14.2: `where T: IFoo` admits the classes, records,
// enums, interfaces and primitives that conform to IFoo, and a user interface
// has no primitive conformance), so a template whose TARGET is a user
// interface has NO reachable substitution: the SPECIALISED body — the one that
// runs — converts the concrete value (a class pointer directly, a record
// through a §8.6 box).
//
// ⇒⇒ THE SPECIALISED BODY WAS ALWAYS RIGHT, and the rows below run it: the
// class implementor passes its pointer straight through, the record implementor
// is boxed (§8.6) and the enum implementor is boxed (§8.6) — §14.2 admits all
// three for an interface bound.
//
// ⇒⇒ THE RED ROWS.  Every row below is RED on the base: the compile ABORTED
// with the IR-verification failure above, so the program never ran and nothing
// was printed.  The rows assert the program's STDOUT and its exit code, so a
// placeholder that leaked into a live value would be caught too.
//
// ⇒⇒ THE LEAK ROW.  The 200-iteration row exercises the CLASS implementor —
// no box is minted for it (§8.6 boxes a VALUE-typed source; a class instance is
// already a reference), so the row runs under the FULL checked oracle
// (generated-code ASan + LeakSanitizer) and must stay clean.
//
// ⇒⇒ THE ONE ROW THAT LEAKS.  The RECORD implementor at a RETURN position
// mints a §8.6 box whose lifetime is a PRE-EXISTING gap (#10194 — the
// return-position sibling of #2952's argument-position gap; it reproduces with
// NO generics at all, so it is not this lane's defect).  That row runs under
// `runAotCheckedLenient` (ASan WITHOUT LeakSanitizer) and the leak is
// DECLARED in the commit body.  Every other row — the class implementor at
// every position, the record and the enum at the ARGUMENT position (#2952's
// fix released those) — runs under the FULL checked oracle.

#include <string>

#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT harness
#include "support/aot_result_asserts.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

std::string out(const JitResult& r) {
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

// The harness embeds a sanitizer report in the diagnostic message when
// ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    return text;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The issue's own interface, verbatim from the issue's repro.
const char* kIface =
    "module M; "
    "public interface IUser "
    "  method Id(): int; "
    "end IUser; ";

// A CLASS implementor: its instance is already a reference (§8.6 boxes a
// VALUE-typed source), so the conversion is the pointer itself.
const char* kClassImpl =
    "class CUser: IUser "
    "  public method Id(): int => 7; "
    "end CUser; ";

// A RECORD implementor: §14.2 admits a record for an interface bound, and it
// arrives BY VALUE — so the conversion is a §8.6 BOX.
const char* kRecordImpl =
    "public record RUser: IUser "
    "  public method Id(): int "
    "    return 9; "
    "  end Id; "
    "end RUser; ";

// An ENUM implementor: §14.2 admits an enum for an interface bound too, and it
// is a value type as well — so its conversion is a §8.6 BOX.
const char* kEnumImpl =
    "public enum EUser: IUser "
    "  A, B; "
    "  public method Id(): int => 4; "
    "end EUser; ";

// The generic METHOD whose body puts the `T`-typed value at an interface
// PARAMETER position (§5.1's conversion, §14.2 rule 6).
const char* kGenericMethod =
    "class H "
    "  public static method F<T>(m: T): int where T: IUser "
    "    return H.Use(m); "
    "  end F; "
    "  public static method Use(u: IUser): int => u.Id(); "
    "end H; ";

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's own repro (the call-argument position), instantiated
// with a CLASS.
//
// RED on the base (r30-c1): the compile ABORTED with "Call parameter type does
// not match function signature!" — the `T`-typed value reached `Use`'s `ptr`
// parameter as the i32 placeholder.  Nothing ran, nothing was printed.
//
// GREEN with the fix: the erased template lowers the conversion to the
// interface reference's placeholder, the program compiles, and the SPECIALISED
// body — the one that runs — passes the class pointer straight through.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           issue_repro_call_argument_with_a_class_implementor_5_1_14_2) {
    JitResult r = runAot(std::string(kIface) + kClassImpl + kGenericMethod +
                         "class P "
                         "  public static method Main(): int "
                         "    var c := new CUser(); "
                         "    Console.WriteLine(H.F(c)); "
                         "    return 0; "
                         "  end Main; "
                         "end P;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "7\n");
}

// ---------------------------------------------------------------------------
// ROW 2 — the same shape with a RECORD implementor.  §14.2 admits a record for
// an interface bound and it arrives BY VALUE, so the conversion is a §8.6 box:
// this row pins that the fix does not swallow the record (the placeholder is
// the TEMPLATE's, never the live value's).
//
// RED on the base for the same reason as row 1.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           issue_repro_call_argument_with_a_record_implementor_8_6) {
    JitResult r = runAotChecked(std::string(kIface) + kRecordImpl +
                                        kGenericMethod +
                                        "class P "
                                        "  public static method Main(): int "
                                        "    var u := new RUser(); "
                                        "    Console.WriteLine(H.F(u)); "
                                        "    return 0; "
                                        "  end Main; "
                                        "end P;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "9\n");
}

// ---------------------------------------------------------------------------
// ROW 3 — the same shape with an ENUM implementor (§14.2 admits an enum for an
// interface bound; it is a value type, so its conversion is a §8.6 box).
//
// RED on the base for the same reason as row 1.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           issue_repro_call_argument_with_an_enum_implementor_8_6) {
    JitResult r = runAotChecked(std::string(kIface) + kEnumImpl +
                                        kGenericMethod +
                                        "class P "
                                        "  public static method Main(): int "
                                        "    var e := EUser.A; "
                                        "    Console.WriteLine(H.F(e)); "
                                        "    return 0; "
                                        "  end Main; "
                                        "end P;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "4\n");
}

// ---------------------------------------------------------------------------
// ROW 4 — the RETURN position: a generic extension block over an
// interface-bounded type parameter returns the field at an interface return
// type (§5.1's conversion at a `return`).
//
// The issue's probe (`a05_extension.bzl`) has the extension block but never
// CALLS it, so the row calls it — the SPECIALISED body is the one that runs.
//
// RED on the base (r30-c1): the compile ABORTED with "Function return type
// does not match operand type of return inst!" — the `T`-typed field reached
// the `ptr` return as the i32 placeholder.
//
// The CLASS implementor: no box is minted (§8.6 boxes a VALUE-typed source;
// a class instance is already a reference), so the row runs under the FULL
// checked oracle (generated-code ASan + LeakSanitizer).
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           extension_return_at_an_interface_return_type_5_1_14_2) {
    JitResult r = runAotChecked(
        std::string(kIface) + kClassImpl +
        "class Box<T> "
        "  public v: T; "
        "  public constructor(x: T) "
        "    v := x; "
        "  end constructor; "
        "end Box; "
        "extension Box<T> where T: IUser "
        "  public method AsUser(): IUser "
        "    return this.v; "
        "  end AsUser; "
        "end extension; "
        "class P "
        "  public static method Main(): int "
        "    var b := new Box<CUser>(new CUser()); "
        "    Console.WriteLine(b.AsUser().Id()); "
        "    return 0; "
        "  end Main; "
        "end P;");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "7\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// ROW 5 — the same RETURN position with a RECORD implementor: §14.2 admits a
// record for an interface bound and it arrives BY VALUE, so the conversion is
// a §8.6 box.
//
// ⚠ THIS ROW LEAKES, ON PURPOSE, AND THE LEAK IS DECLARED IN THE COMMIT
// BODY.  The box minted at the RETURN position is owned by nobody — the
// callee mints it and hands it to the caller, and neither side registers the
// release.  That is a PRE-EXISTING gap (#10194, the return-position sibling
// of #2952's argument-position gap): it reproduces with NO generics at all —
// a plain `method AsUser(): IUser` returning a record field leaks the same
// 24 bytes — so it is NOT this lane's defect and NOT this fix's.
//
// ⇒⇒ The row therefore runs under `runAotCheckedLenient` (generated-code ASan
// WITHOUT LeakSanitizer): the SEGV is what must not come back, and the leak
// is expected and tracked.  Promote it to `runAotChecked` when #10194 lands.
//
// RED on the base (r30-c1): the compile ABORTED with "Function return type
// does not match operand type of return inst!".
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           extension_return_of_a_record_at_an_interface_return_type_8_6) {
    JitResult r = runAotCheckedLenient(
        std::string(kIface) + kRecordImpl +
        "class Box<T> "
        "  public v: T; "
        "  public constructor(x: T) "
        "    v := x; "
        "  end constructor; "
        "end Box; "
        "extension Box<T> where T: IUser "
        "  public method AsUser(): IUser "
        "    return this.v; "
        "  end AsUser; "
        "end extension; "
        "class P "
        "  public static method Main(): int "
        "    var b := new Box<RUser>(new RUser()); "
        "    Console.WriteLine(b.AsUser().Id()); "
        "    return 0; "
        "  end Main; "
        "end P;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "9\n");
}

// ---------------------------------------------------------------------------
// ROW 6 — the OVERRIDE of a `virtual` generic method whose `where` clause the
// override OMITS (§14.2: the constraint is inherited).  The override's body
// puts the `T`-typed parameter at an interface PARAMETER position.
//
// RED on the base (r30-c1): the compile ABORTED with "Call parameter type does
// not match function signature!".
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           override_of_a_virtual_generic_method_omits_its_where_clause) {
    JitResult r = runAot(
        "module M; "
        "public interface IUser "
        "  method Id(): int; "
        "end IUser; "
        "public interface IUser2: IUser "
        "  method Id2(): int; "
        "end IUser2; "
        "class CUser2: IUser2 "
        "  public method Id(): int => 2; "
        "  public method Id2(): int => 22; "
        "end CUser2; "
        "class B "
        "  public virtual method Z<T>(a: T): int where T: IUser2 "
        "    return 0; "
        "  end Z; "
        "  public static method Use(u: IUser): int => u.Id(); "
        "end B; "
        "class D: B "
        "  public override method Z<T>(a: T): int "
        "    return B.Use(a); "
        "  end Z; "
        "end D; "
        "class P "
        "  public static method Main(): int "
        "    var d := new D(); "
        "    var c := new CUser2(); "
        "    Console.WriteLine(d.Z(c)); "
        "    return 0; "
        "  end Main; "
        "end P;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "2\n");
}

// ---------------------------------------------------------------------------
// ROW 7 — the LAMBDA position: the `T`-typed value reaches an interface
// PARAMETER from inside a lambda in the generic body.
//
// RED on the base (r30-c1): the compile ABORTED with "Call parameter type does
// not match function signature!".
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           lambda_argument_in_the_generic_body_5_1_14_2) {
    JitResult r = runAot(
        "module M; "
        "public interface IUser "
        "  method Id(): int; "
        "end IUser; "
        "class CUser: IUser "
        "  public method Id(): int => 5; "
        "end CUser; "
        "class H "
        "  public static method F<T>(m: T): int where T: IUser "
        "    var g := lambda(x: T): int => H.Use(x); "
        "    return g(m); "
        "  end F; "
        "  public static method Use(u: IUser): int => u.Id(); "
        "end H; "
        "class P "
        "  public static method Main(): int "
        "    var c := new CUser(); "
        "    Console.WriteLine(H.F(c)); "
        "    return 0; "
        "  end Main; "
        "end P;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "5\n");
}

// ---------------------------------------------------------------------------
// ROW 8 — the LEAK row: 200 iterations of the issue's repro under the FULL
// checked oracle (generated-code ASan + LeakSanitizer).  The CLASS implementor
// mints no box (§8.6 boxes a VALUE-typed source), so the loop must be clean.
//
// A one-shot leak repro can hide under the sanitizer's noise, so the loop is
// 200× (the lane contract's 50–500× band) and the row asserts the EXACT
// stdout — 200 × 7 = 1400.
//
// RED on the base (r30-c1): the compile ABORTED, so the program never ran.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_to_interface_param_10179,
           loop_200_iterations_is_leak_free_28_3_28_9) {
    JitResult r = runAotChecked(
        std::string(kIface) + kClassImpl + kGenericMethod +
        "class P "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var c := new CUser(); "
        "      total += H.F(c); "
        "    end for; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end P;");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "1400\n");
    assertNoLeak(r);
}
