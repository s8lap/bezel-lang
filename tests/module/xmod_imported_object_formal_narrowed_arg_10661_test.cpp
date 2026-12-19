// fix #10661 (§22.6 *The argument's static type* / §5.1 / §8.6 *Boxing of
// values* / §7.4 *Null narrowing* / §2.8.3 rule 4, v0.362): a §7.4-NARROWED
// nullable VALUE argument (`n: int?` after `if n <> null`) passed to an
// IMPORTED member whose formal is `Object` reached the callee UNBOXED — the
// `{i8, i32}` carrier was passed where the boxed `Object` is expected — and
// the LLVM verifier refused the module on a LEGAL program:
//
//   Call parameter type does not match function signature!
//     %5 = load { i8, i32 }, ptr %2, align 4
//    ptr  call void @"bz$XL3.BoxO1$ctor"(ptr %4, { i8, i32 } %5)
//   bezelc: codegen error: IR verification failed (malformed IR emitted, ...)
//
// THE SPEC. §22.6 (v0.362): "a read of a binding §7.4 has narrowed non-null is
// of its non-nullable type" — so the narrowed `n` is an `int` at the call.
// §5.1 / §8.6: a VALUE-typed argument bound to an `Object` formal is BOXED at
// the call site. §2.8.3 rule 4: the program types and runs the same way
// whichever artifact declared the member — the SAME class declared LOCALLY
// runs and prints `5`.
//
// THE DEFECT is in the IMPORTED-callee argument path (an imported member has
// no reconstructed AST, so the local-callee path `buildOrderedArgs` cannot run
// — #1221): that hand-rolled path never applied the §8.6 boxing helper
// `boxForTarget` the local-callee path applies.
//
// THE FIX boxes the argument where the imported callee's `Object`/interface
// formal takes a reference and the lowered argument is still a VALUE — in
// `emitMethodCall` (every imported method: static, instance, overloaded,
// extension, `?.`) and in `lowerNew`'s two imported-constructor arms
// (positional and named).
//
// THE BOX MUST BE THE ONE THE CALLEE WOULD HAVE MADE. §8.6's box is identified
// by its VTABLE (word 0) and the descriptor chain behind it, and §2.8.3 rule 4
// makes a type's identity program-wide. The importer's own box vtable for an
// IMPORTED record/enum is an internal copy (`bvt$box$<Type>`); the box that
// crosses carries the EXPORTER's exported one (`bvt$box$<module>.<Type>`,
// #2797), which both modules name. A type the CALLER's module declares keeps
// its own vtable (the callee cannot name the type). A type whose box vtable
// is minted per module and has no exported twin (an inline array, a span,
// the unit value) is REFUSED with a located diagnostic naming the argument's
// type and the formal's — every such shape aborted in the verifier on the
// base, so no program that compiled before is refused.
//
// fix #10782 (§8.6 / §2.8.3 rule 4, v0.363) EXTENDED the set that crosses: an
// imported CHOICE (the exporter mints its box vtable under #2797's export
// gate, exactly like a record's and an enum's), an imported GENERIC record
// and a `Range<T>` (both box vtables are now program-wide, linkonce_odr, like
// the per-instantiation descriptor `td$<inst>` of #3359). The refusal row
// below therefore names an INLINE ARRAY — the shape whose box still has no
// program-wide identity.
//
// §16.3 KEEPS PRECEDENCE: a `Range<T>` at an imported `IEnumerable<T>` formal
// is converted by its own rule (#6998) and never reaches the §8.6 box — pinned
// by codegen_range_to_ienumerable_6998's three `imported_*` rows.
//
// RED on the base (the fix's parent): every row below aborts the compile
// with the verifier message quoted above.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The issue's literal library (`XL3.bzl`) — `BoxO1`: a single constructor with
// an `Object` formal; `BoxO2`: an OVERLOADED constructor set (`Object` /
// `string`); `M`: a single static method `F` with an `Object` formal and an
// OVERLOADED static method `G` (`Object` / `string`).
//
// PLUS the value types the §8.6 claim is measured over: `Pt` (a RECORD) and
// `Color` (an ENUM) — both declared in the SAME module as the callee, which
// is the shape whose box the callee CAN recognise (§8.6, §2.8.3 rule 4) — and
// the four `Object`-surface readers the §8.5 / §8.3 answers are read through.
const char* kLib =
    "module XL3; import System; "
    "public record Pt(X: int, Y: int); "
    "public enum Color Red, Green; end Color; "
    "public class BoxO1 "
    "  public K: string; "
    "  public constructor(x: Object) K := x.ToString(); end constructor; "
    "end BoxO1; "
    "public class BoxO2 "
    "  public K: string; "
    "  public constructor(x: Object) K := x.ToString(); end constructor; "
    "  public constructor(x: string) K := \"s\"; end constructor; "
    "end BoxO2; "
    "public class M "
    "  public static method F(x: Object): string return x.ToString(); end F; "
    "  public static method G(x: Object): string return x.ToString(); end G; "
    "  public static method G(x: string): string return \"s\"; end G; "
    "  public static method IsPt(x: Object): bool return x is Pt; end IsPt; "
    "  public static method IsColor(x: Object): bool return x is Color; "
    "    end IsColor; "
    "  public static method Eq(x: Object): bool return x.Equals(x); end Eq; "
    "  public static method Hash(x: Object): int return x.GetHashCode(); "
    "    end Hash; "
    "end M;";

// The issue's literal caller (`Main.bzl`): the narrowed read is the argument.
std::string appSource(const std::string& body) {
    return "module App; import System; import XL3; "
           "public class Program "
           "  public static method Run(n: int?) "
           "    if n <> null then " + body +
           "    end if; "
           "  end Run; "
           "  public static method Main(): int "
           "    Run(5); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runImported(const std::string& body) {
    return runAotModules({ModuleSource{"XL3", kLib},
                          ModuleSource{"App", appSource(body)}},
                         "App");
}

// A caller that passes a VALUE of the LIBRARY's own type at an IMPORTED
// member's `Object` formal.
JitResult runImportedValue(const std::string& body) {
    return runAotModules(
        {ModuleSource{"XL3", kLib},
         ModuleSource{"App",
                      "module App; import System; import XL3; "
                      "public class Program "
                      "  public static method Main(): int " + body +
                          "    return 0; "
                      "  end Main; "
                      "end Program;"}},
        "App");
}

// The program compiled (no verifier abort), ran to completion and printed
// EXACTLY the expected output.
void expectRan(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's literal repro: `new BoxO1(n)` — a SINGLE imported constructor
// whose formal is `Object`.
//
// RED on the base: the `{i8, i32}` carrier at the callee's `ptr` parameter.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           single_imported_ctor_object_formal_narrowed_arg_spec_22_6) {
    JitResult r = runImported("Console.WriteLine(new BoxO1(n).K); ");
    expectRan(r, "5\n");
}

// The issue's first variant: `new BoxO2(n)` — an OVERLOADED imported
// constructor set whose winner takes the `Object` formal (the `string`
// candidate does not admit an `int`).
//
// RED on the base: the same verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           overloaded_imported_ctor_object_formal_narrowed_arg_spec_22_6) {
    JitResult r = runImported("Console.WriteLine(new BoxO2(n).K); ");
    expectRan(r, "5\n");
}

// The issue's second variant: `M.F(n)` — a SINGLE imported static method
// whose formal is `Object`.
//
// RED on the base: the same verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           imported_static_method_object_formal_narrowed_arg_spec_22_6) {
    JitResult r = runImported("Console.WriteLine(M.F(n)); ");
    expectRan(r, "5\n");
}

// The issue's third variant: `M.G(n)` — an OVERLOADED imported static method
// whose winner takes the `Object` formal.
//
// RED on the base: the same verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           overloaded_imported_static_method_object_formal_narrowed_arg_spec_22_6) {
    JitResult r = runImported("Console.WriteLine(M.G(n)); ");
    expectRan(r, "5\n");
}

// A RECORD at an IMPORTED member's `Object` formal. The box carries the
// exporter's exported box vtable, so the callee reads the record it declared.
//
// §8.5: a record's default rendering is its positional form ("Pt(X: 1, Y: 2)")
// — the SAME rendering the LOCAL twin prints (§2.8.3 rule 4).
//
// RED on the base: the verifier abort (the record never reached the callee).
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           imported_record_object_formal_cross_module_spec_8_6) {
    JitResult r = runImportedValue(
        "Console.WriteLine(M.F(new Pt(1, 2))); ");
    expectRan(r, "Pt(X: 1, Y: 2)\n");
}

// An ENUM at an IMPORTED member's `Object` formal.
//
// §8.5: an enum's default rendering is its QUALIFIED name ("XL3.Color") —
// the module that declares it, which is the module the LOCAL twin declares it
// in too when the twin keeps the type in the library.
//
// RED on the base: the verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           imported_enum_object_formal_cross_module_spec_8_6) {
    JitResult r = runImportedValue("Console.WriteLine(M.F(Color.Red)); ");
    expectRan(r, "XL3.Color\n");
}

// The §8.5 / §8.3 Object surface of the boxed RECORD, read by the IMPORTED
// callee: `is` (the type test), `Equals` and `GetHashCode`.
//
// A box carrying the importer's INTERNAL vtable answers `is Pt` FALSE for the
// very type it holds. The correct answers are the ones the LOCAL twin prints: `True` (it IS a `Pt`), `False` (it is not a
// `Color`), `True` (a value equals itself) and a real hash.
//
// RED on the base: the verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           imported_record_object_surface_cross_module_spec_8_6) {
    JitResult r = runImportedValue(
        "Console.WriteLine(M.IsPt(new Pt(1, 2))); "
        "Console.WriteLine(M.IsColor(new Pt(1, 2))); "
        "Console.WriteLine(M.Eq(new Pt(1, 2))); "
        "Console.WriteLine(M.Hash(new Pt(1, 2))); ");
    expectRan(r, "True\nFalse\nTrue\n16370\n");
}

// ---------------------------------------------------------------------------
// The shapes beyond the issue's literal repro: each is a separate arm of the
// imported-callee argument path, or a separate vtable decision.
// ---------------------------------------------------------------------------

namespace {

// `IArea` / `Sq`: a record that implements an interface — §8.6 boxes a value
// at an INTERFACE formal exactly as at `Object`. `Inst`: INSTANCE methods (the
// receiver occupies argument slot 0). `Named2`: a two-parameter constructor,
// for the NAMED-argument arm. `S`: the `Object` surface readers.
const char* kLibShapes =
    "module XS; import System; "
    "public interface IArea method Area(): int; end IArea; "
    "public record Sq(S: int): IArea "
    "  public method Area(): int return S * S; end Area; "
    "end Sq; "
    "public class Inst "
    "  public constructor() end constructor; "
    "  public method A(v: IArea): int return v.Area(); end A; "
    "  public method F(x: Object): string return \"i:\" + x.ToString(); end F; "
    "end Inst; "
    "public class Named2 "
    "  public K: string; "
    "  public constructor(x: Object, n: int) K := x.ToString(); "
    "    end constructor; "
    "end Named2; "
    "public class S "
    "  public static method IsInt(x: Object): bool return x is int; end IsInt; "
    "  public static method Eq2(a: Object, b: Object): bool "
    "    return a.Equals(b); end Eq2; "
    "end S;";

JitResult runShapes(const std::string& decls, const std::string& body) {
    return runAotModules(
        {ModuleSource{"XS", kLibShapes},
         ModuleSource{"App",
                      "module App; import System; import XS; " + decls +
                          "public class Program "
                          "  public static method Main(): int " + body +
                          "    return 0; "
                          "  end Main; "
                          "end Program;"}},
        "App");
}

}  // namespace

// An imported INSTANCE method: a record at its INTERFACE formal (dispatched
// through the box's interface table by the callee) and an `int` at its
// `Object` formal.
//
// RED on the base: the verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           imported_instance_method_interface_and_object_formals_spec_8_6) {
    JitResult r = runShapes(
        "",
        "var i := new Inst(); "
        "Console.WriteLine(i.A(new Sq(3))); "
        "Console.WriteLine(i.F(7)); ");
    expectRan(r, "9\ni:7\n");
}

// The NAMED-argument arm of an imported constructor (§22.5): its arguments
// are placed by name through a separate loop from the positional arm's.
//
// RED on the base: the verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           imported_ctor_named_argument_object_formal_spec_8_6) {
    JitResult r = runShapes(
        "",
        "var h := new Named2(n := 1, x := 5); "
        "Console.WriteLine(h.K); ");
    expectRan(r, "5\n");
}

// A record the CALLER's module declares, at an imported `Object` formal: the
// callee cannot name the type, so every answer comes through the box's own
// vtable — `Equals` on two boxes of the type, and a type test that must say
// it is NOT an `int`.
//
// RED on the base: the verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           caller_module_record_at_imported_object_formal_spec_8_6) {
    JitResult r = runShapes(
        "public record PtApp(X: int, Y: int); ",
        "var p := new PtApp(1, 2); "
        "Console.WriteLine(S.Eq2(p, new PtApp(1, 2))); "
        "Console.WriteLine(S.Eq2(p, new PtApp(2, 2))); "
        "Console.WriteLine(S.IsInt(p)); ");
    expectRan(r, "True\nFalse\nFalse\n");
}

// THREE modules: the record is declared in `C3`, the callee in `B3` (which
// imports `C3`), the caller in `App`. The box carries `C3`'s exported vtable,
// which `B3` names too, so `B3`'s type test on it answers for the same type
// (§2.8.3 rule 4: one identity program-wide, whichever module declares it).
//
// RED on the base: the verifier abort.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           record_of_a_third_module_at_imported_object_formal_spec_2_8_3) {
    JitResult r = runAotModules(
        {ModuleSource{"C3", "module C3; import System; "
                            "public record Pt3(X: int, Y: int);"},
         ModuleSource{"B3",
                      "module B3; import System; import C3; "
                      "public class M3 "
                      "  public static method F(x: Object): string "
                      "    return x.ToString(); end F; "
                      "  public static method IsPt3(x: Object): bool "
                      "    return x is Pt3; end IsPt3; "
                      "end M3;"},
         ModuleSource{"App",
                      "module App; import System; import C3; import B3; "
                      "public class Program "
                      "  public static method Main(): int "
                      "    var p := new Pt3(1, 2); "
                      "    Console.WriteLine(M3.F(p)); "
                      "    Console.WriteLine(M3.IsPt3(p)); "
                      "    return 0; "
                      "  end Main; "
                      "end Program;"}},
        "App");
    expectRan(r, "Pt3(X: 1, Y: 2)\nTrue\n");
}

// A shape whose box has NO program-wide identity — an INLINE ARRAY at an
// imported `Object` formal: its box vtable is minted per module, so the
// callee's type test on the box would answer for a different identity. It
// is REFUSED with a located diagnostic that names the ARGUMENT's type and
// the FORMAL's own type — not the verifier's module dump.
//
// (This row named a `Range<int>` until #10782: a `Range<T>`'s box vtable is
// program-wide now, so the `Range<int>` at an imported `Object` formal is
// ADMITTED and runs — pinned by
// xmod_imported_object_formal_choice_gen_range_10782's `imported_range_*`
// rows.)
//
// RED on the base: the compile aborts in the verifier, which names neither.
BEZEL_TEST(xmod_imported_object_formal_narrowed_arg_10661,
           inline_array_at_imported_object_formal_refusal_names_both_types_spec_8_6) {
    JitResult r = runShapes("", "var a: [3]int := [1, 2, 3]; "
                                 "Console.WriteLine(S.IsInt(a)); ");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    bool named = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("passing a `[3]int` value to the `Object` "
                           "parameter of an imported member") !=
                std::string::npos)
            named = true;
    }
    BEZEL_EXPECT_TRUE(named);
}
