// fix #10782 (§8.6 *Boxing of values* / §2.8.3 rule 4, v0.363): a CHOICE, a
// GENERIC RECORD instantiation and a `Range<T>` passed to an IMPORTED
// member's `Object` formal are REFUSED —
//
//   app.bzl:4:27: passing a `Gen<int>` value to the `Object` parameter of an
//   imported member is not yet supported: the argument has to be boxed there
//   (§8.6), and this module cannot mint a box of that type the declaring
//   module would recognise (§2.8.3 rule 4)
//
// while the SINGLE-MODULE twin of every one of them compiles and runs
// (§2.8.3 rule 4: "the program types and runs the same way whichever
// artifact declared the member").
//
// THE SPEC. §8.6 (v0.363): "When a value type is used where `Object` (or an
// interface implemented by the value type) is expected, the value is boxed".
// §2.8.3 rule 4 (v0.363): one runtime type identity per monomorphization
// "regardless of which artifact produced the value or performs the test" —
// so the box the IMPORTER mints must carry a vtable the DECLARING module
// recognises.
//
// THE DEFECT is in the imported-callee argument path: `boxValueArgsForImportedCallee`
// (#10661) and the two imported-constructor arms of `lowerNew` box the
// argument, but `importedCalleeBoxVtable` REFUSED three kinds whose box
// vtable it could not name in the declaring module:
//   * an imported CHOICE — the exporter mints its box vtable under #2797's
//     export gate (`bvt$box$<module>.<Type>`, ExternalLinkage) exactly like a
//     record's and an enum's, but the consumer-side declaration (#2797) and
//     the choice arm of the gate were both missing;
//   * an imported GENERIC record — the exporter mints a per-instantiation box
//     vtable only for the instantiations IT uses (there is no exported twin
//     to name), while the per-instantiation DESCRIPTOR the type test compares
//     (`td$<Type>_<args>`) is program-wide (#3359's linkonce_odr);
//   * a `Range<T>` — a builtin whose box vtable and descriptor are minted on
//     demand, per module.
//
// THE FIX extends #10661's mechanism to those three kinds — no new mechanism:
//   * the CHOICE uses the EXPORTER's exported box vtable (the #2797
//     mechanism, one line of consumer-side declaration away);
//   * the GENERIC RECORD and the `Range<T>` use this module's own box
//     vtable, whose IDENTITY is now program-wide: the generic record's
//     per-instantiation box vtable (named by its rule-3 identity) and the
//     Range's box vtable (`bvt$rngbox$int`) are linkonce_odr, exactly like
//     the per-instantiation descriptor `td$Gen_int` (#3359) and the shared
//     record descriptor `btd$<R>` (#2797) already are. Without that, the
//     box's `Equals` slot — which compares the two boxes' word 0, the
//     vtable — answers FALSE across the boundary where the single-module
//     twin answers TRUE.
//
// The generic record's per-instantiation box vtable is named by the
// instantiation's FULL §2.8.3 rule-3 identity (the declaring module, the
// qualified name with its arity, and each argument's own identity), so two
// different types never share one linkonce_odr vtable — a coarser name merged
// them, and the merged vtable kept one type's layout-dependent `Equals`
// thunk, which the other type's (smaller) box was then read through (an
// out-of-bounds read of the payload).
//
// WHAT THE ROWS PIN. Each of the first EIGHT rows runs TWO real modules
// (`runAotModules`): the library declares the member with the `Object`
// formal, the application passes the value. The expected stdout is the
// SINGLE-MODULE twin's, byte for byte (the twins are in the lane's probe
// directory, harvested into the conformance corpus). The LAST TWO rows are
// the suite's two boundary controls (green on the base; each RED under a
// plausible wrong fix named at the row) and run THREE real modules: two
// boxes of two different types compared through the imported callee.
//
// RED on the base (the fix's parent): each of the first EIGHT rows is a
// COMPILE failure — the refusal above names the argument's type and the
// formal's. The last two compile and answer `False` on the base; they are
// RED under the wrong fix named at each row (the merged vtable's
// layout-dependent `Equals` thunk read the other type's smaller box out of
// bounds).
//
// ⚠ THE BOX IS NOT RELEASED, and that is #10661's deliberate policy: the
// imported callee's body is not visible here, so nothing proves it keeps no
// reference (the in-module policy for an unprovable callee, #2952/#7998).
// A leak of the box, never a dangling reference. So these rows assert the
// program's stdout and exit code (as the neighbouring #10661 rows do) and
// NOT a zero leak count; the ASan leg (BEZEL_AOT_FORCE_SANITIZE=address)
// still catches a use-after-free or a buffer overflow, which is what the
// 200-iteration row is for.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The library: the three value kinds of the issue, the member whose formal is
// `Object` (a static method and a constructor), and the §8.5 / §8.3 Object
// surface the callee reads the boxed value through.
const char* kLib =
    "module XL; import System; "
    "public choice Shape Circle(radius: int), Square(side: int); end Shape; "
    "public record Gen<T>(V: T); "
    "public class BoxO1 "
    "  public K: string; "
    "  public constructor(x: Object) K := x.ToString(); end constructor; "
    "end BoxO1; "
    "public class M "
    "  public static method F(x: Object): string return x.ToString(); end F; "
    "  public static method IsShape(x: Object): bool return x is Shape; "
    "    end IsShape; "
    "  public static method IsGen(x: Object): bool return x is Gen<int>; "
    "    end IsGen; "
    "  public static method Val(x: Object): int return (x as Gen<int>)!.V; "
    "    end Val; "
    "  public static method Eq(x: Object): bool return x.Equals(x); end Eq; "
    "  public static method Eq2(a: Object, b: Object): bool "
    "    return a.Equals(b); end Eq2; "
    "  public static method NewShape(): Object return Shape.Circle(3); "
    "    end NewShape; "
    "  public static method NewGen(): Object return new Gen<int>(7); "
    "    end NewGen; "
    "  public static method NewRange(): Object return 1..4; end NewRange; "
    "end M;";

// The application's body, wrapped in the `Main` of the entry module.
JitResult runApp(const std::string& body) {
    return runAotModules(
        {ModuleSource{"XL", kLib},
         ModuleSource{"App",
                      "module App; import System; import XL; "
                      "public class Program "
                      "  public static method Main(): int " + body +
                          "    return 0; "
                          "  end Main; "
                          "end Program;"}},
        "App");
}

// The program compiled (no verifier abort, no refusal), ran to completion and
// printed EXACTLY the expected output.
void expectRan(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// §8.5: a choice's default rendering is its case and payload
// ("Shape.Circle(radius: 3)"); a record's is its positional form
// ("Gen(V: 7)"); a `Range<int>`'s is its six-component form.
constexpr const char* kChoiceText = "Shape.Circle(radius: 3)";
constexpr const char* kGenText = "Gen(V: 7)";
constexpr const char* kRangeText =
    "Range(Start: 1, End: 4, Step: 1, IsEndInclusive: True, IsOpenEnded: "
    "False, IsEmpty: False)";

// --- the §2.8.3 rule-3 rows (TWO libraries, two SAME-NAMED generic records)
// ---
//
// `MA` and `MB` each declare a PUBLIC generic record called `Gen`: §2.8.3
// rule 3 (v0.363) — "two modules each declaring a public type of the same name
// declare two unrelated types". `MA2.Make()` and `N.NewGen()` mint one box of
// each, and `N.Eq2` (the IMPORTED callee) compares them.
//
// `MA.Gen<T>` has a second field, so `MA`'s box is LARGER than `MB`'s. The
// application names NEITHER `Gen` (it is ambiguous there by rule 3 — the two
// imports are two unrelated types), so each box is minted inside the module
// that declares its type.
constexpr const char* kDiffLayoutMA =
    "module MA; import System; "
    "public record Gen<T>(V: T, S: string); "
    "public class MA2 "
    "  public static method Make(): Object return new Gen<int>(7, \"aaaa\"); "
    "  end Make; "
    "end MA2;";
constexpr const char* kDiffLayoutMB =
    "module MB; import System; "
    "public record Gen<T>(V: T); "
    "public class N "
    "  public static method Eq2(a: Object, b: Object): bool "
    "    return a.Equals(b); end Eq2; "
    "  public static method NewGen(): Object return new Gen<int>(7); "
    "  end NewGen; "
    "end N;";

// The THREE-module program of the rule-3 rows: the application imports both
// libraries and compares one box of each through the IMPORTED callee.
JitResult runSameNamedGenerics(const std::string& ma, const std::string& mb) {
    return runAotModules(
        {ModuleSource{"MA", ma},
         ModuleSource{"MB", mb},
         ModuleSource{"App",
                      "module App; import System; import MA; import MB; "
                      "public class Program "
                      "  public static method Main(): int "
                      "    Console.WriteLine(N.Eq2(MA2.Make(), N.NewGen())); "
                      "    return 0; "
                      "  end Main; "
                      "end Program;"}},
        "App");
}

}  // namespace

// A CHOICE at an IMPORTED METHOD's `Object` formal: the callee reads it
// through the §8.5 / §8.3 Object surface — `ToString`, the `is` type test
// and `Equals`.
//
// RED on the base: the refusal ("passing a `Shape` value to the `Object`
// parameter of an imported member ...").
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_choice_at_method_object_formal_spec_8_6) {
    JitResult r = runApp(
        "Console.WriteLine(M.F(Shape.Circle(3))); "
        "Console.WriteLine(M.IsShape(Shape.Circle(3))); "
        "Console.WriteLine(M.Eq(Shape.Circle(3))); ");
    expectRan(r, std::string(kChoiceText) + "\nTrue\nTrue\n");
}

// A CHOICE at an IMPORTED CONSTRUCTOR's `Object` formal — the other arm of
// the imported-callee argument path (`lowerNew`'s imported-constructor arms,
// #10661).
//
// RED on the base: the same refusal.
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_choice_at_constructor_object_formal_spec_8_6) {
    JitResult r = runApp("Console.WriteLine(new BoxO1(Shape.Circle(3)).K); ");
    expectRan(r, std::string(kChoiceText) + "\n");
}

// A GENERIC RECORD instantiation (`Gen<int>`) at an IMPORTED METHOD's
// `Object` formal. The callee reads it through `ToString`, the `is` type
// test, the `as` cast (the record's field) and `Equals`.
//
// §12.7: the type test `x is Gen<int>` matches the instantiation, not the
// erased declaration.
//
// RED on the base: the refusal ("passing a `Gen<int>` value ...").
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_generic_record_at_method_object_formal_spec_8_6) {
    JitResult r = runApp(
        "Console.WriteLine(M.F(new Gen<int>(7))); "
        "Console.WriteLine(M.IsGen(new Gen<int>(7))); "
        "Console.WriteLine(M.Val(new Gen<int>(7))); "
        "Console.WriteLine(M.Eq(new Gen<int>(7))); ");
    expectRan(r, std::string(kGenText) + "\nTrue\n7\nTrue\n");
}

// A GENERIC RECORD instantiation at an IMPORTED CONSTRUCTOR's `Object`
// formal.
//
// RED on the base: the same refusal.
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_generic_record_at_constructor_object_formal_spec_8_6) {
    JitResult r = runApp("Console.WriteLine(new BoxO1(new Gen<int>(7)).K); ");
    expectRan(r, std::string(kGenText) + "\n");
}

// A `Range<int>` at an IMPORTED METHOD's `Object` formal.
//
// §16.3: a `Range<T>` at an `IEnumerable<T>` formal is converted by its own
// rule (#6998) and never reaches this path — only the `Object` formal does.
//
// RED on the base: the refusal ("passing a `Range<int>` value ...").
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_range_at_method_object_formal_spec_8_6) {
    JitResult r = runApp(
        "Console.WriteLine(M.F(1..4)); "
        "Console.WriteLine(M.Eq(1..4)); ");
    expectRan(r, std::string(kRangeText) + "\nTrue\n");
}

// A `Range<int>` at an IMPORTED CONSTRUCTOR's `Object` formal.
//
// RED on the base: the same refusal.
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_range_at_constructor_object_formal_spec_8_6) {
    JitResult r = runApp("Console.WriteLine(new BoxO1(1..4).K); ");
    expectRan(r, std::string(kRangeText) + "\n");
}

// §2.8.3 rule 4 (v0.363): ONE runtime type identity, "regardless of which
// artifact produced the value or performs the test". The value the IMPORTER
// boxes and the value the CALLEE boxes are two boxes of the SAME type, so
// `Equals` must answer TRUE — the answer the single-module twin prints.
//
// This is the row that needs the box vtable's identity to be program-wide
// (`bvt$box$<module>.<Type>_<args>` and `bvt$rngbox$int` linkonce_odr, like
// `td$Gen_int`): the box's `Equals` slot compares the two boxes' word 0, the
// vtable.
//
// RED on the base: the refusal (the program does not compile at all).
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_box_equals_the_callees_own_box_spec_2_8_3) {
    JitResult r = runApp(
        "Console.WriteLine(M.Eq2(Shape.Circle(3), M.NewShape())); "
        "Console.WriteLine(M.Eq2(new Gen<int>(7), M.NewGen())); "
        "Console.WriteLine(M.Eq2(1..4, M.NewRange())); ");
    expectRan(r, "True\nTrue\nTrue\n");
}

// The 200-iteration row: the boxes ALLOCATE (one per argument, §8.6), so
// this is the leg that would catch a use-after-free or an overflow in the
// ASan run (BEZEL_AOT_FORCE_SANITIZE=address) — a box freed while the
// callee still reads it, or a box whose payload is written twice.
//
// The box LEAK is #10661's deliberate policy (the imported callee's body is
// not visible, so nothing proves it keeps no reference), so this row pins
// the program's OUTPUT over 200 iterations, not a leak count.
//
// RED on the base: the refusal.
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           imported_choice_gen_range_loop_200_spec_8_6) {
    JitResult r = runApp(
        "for var i in 0..<200 do "
        "  Console.WriteLine(M.F(Shape.Circle(3))); "
        "  Console.WriteLine(M.F(new Gen<int>(7))); "
        "  Console.WriteLine(M.F(1..4)); "
        "end for; ");
    std::string expected;
    for (int i = 0; i < 200; ++i)
        expected += std::string(kChoiceText) + "\n" + kGenText + "\n" +
                    kRangeText + "\n";
    expectRan(r, expected);
}

// §2.8.3 rule 3 (v0.363): "two modules each declaring a public type of the
// same name declare two unrelated types". TWO SAME-NAMED generic records
// (`MA.Gen<T>` and `MB.Gen<T>`) are two types, so a box of one is NOT equal
// to a box of the other — the `Equals` the IMPORTED callee answers must be
// FALSE. The two layouts differ, so this is also the memory-safety form.
//
// A BOUNDARY CONTROL (green on the base, which mints no linkonce_odr box
// vtable): the per-instantiation BOX vtable of a generic record is
// PROGRAM-WIDE (linkonce_odr) so that ONE type boxes to ONE vtable whichever
// artifact minted the box (§2.8.3 rule 4 — the row above), and the NAME the
// linker merges on must be the type's identity. It is RED under the plausible
// wrong fix of the round-0 `779c8740e`, which named the vtable
// `bvt$box$<Type>_<args>` with no module: the two unrelated `Gen<int>`s shared
// ONE vtable, ONE module's layout-dependent `Equals` thunk read the other
// module's smaller box out of bounds, and the program SEGFAULTED (MEASURED
// standalone, 10/10 runs, exit 139; the harness reports the dying program as
// a run timeout).
BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           two_same_named_generic_records_of_different_layouts_spec_2_8_3) {
    JitResult r = runSameNamedGenerics(kDiffLayoutMA, kDiffLayoutMB);
    expectRan(r, "False\n");
}

// §2.8.3 rule 3 (v0.363), the NULLABLE component of an argument's identity:
// `Q?` is not a record named `Qn` — two types, so a box of one never equals
// a box of the other.
//
// A BOUNDARY CONTROL (green on the base, which mints no linkonce_odr box
// vtable): it is RED under the plausible wrong fix of 7d7ef6b08, which spelled
// the box vtable's arguments by `mangleTypeRefForSymbol` — a nullable type
// marked by appending `n` — so `Gen<Q?>` and `Gen<Qn>` minted ONE
// linkonce_odr name (`bvt$box$MA.Gen.1$MA.Qn`), the linker merged the two
// vtables, and `Gen<Qn>`'s layout-dependent `Equals` thunk read the smaller
// `Gen<Q?>` box out of bounds: SIGSEGV, exit 139 (MEASURED standalone). The
// ASan leg cannot see that read: a dependency's `.o` carries no redzones.
// The base and the single-module twin print `False` twice.
static JitResult runNullablePair(const std::string& ma,
                                 const std::string& mb) {
    return runAotModules(
        {ModuleSource{"MA", ma}, ModuleSource{"MB", mb},
         ModuleSource{"App",
                      "module App; import System; import MA; import MB; "
                      "public class Program "
                      "  public static method Main(): int "
                      "    Console.WriteLine(N.Eq2(MA2.Make(), N.NewGen())); "
                      "    Console.WriteLine(N.Eq2(N.NewGen(), MA2.Make())); "
                      "    return 0; "
                      "  end Main; "
                      "end Program;"}},
        "App");
}
constexpr const char* kNullableMBHead =
    "module MB; import System; import MA; "
    "public class N "
    "  public static method Eq2(a: Object, b: Object): bool "
    "    return a.Equals(b); end Eq2; ";

BEZEL_TEST(xmod_imported_object_formal_choice_gen_range_10782,
           nullable_argument_is_not_a_type_named_with_an_n_suffix_spec_2_8_3) {
    JitResult r = runNullablePair(
        "module MA; import System; "
        "public record Q(V: int); "
        "public record Qn(V: long, S: string, W: long, Z: long); "
        "public record Gen<T>(V: T); "
        "public class MA2 "
        "  public static method Make(): Object "
        "    return new Gen<Qn>(new Qn(1L, \"y\", 2L, 3L)); end Make; "
        "end MA2;",
        std::string(kNullableMBHead) +
            "  public static method NewGen(): Object "
            "    var q: Q? := new Q(1); "
            "    return new Gen<Q?>(q); "
            "  end NewGen; "
            "end N;");
    expectRan(r, "False\nFalse\n");
}
