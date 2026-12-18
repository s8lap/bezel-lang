// Regression test for issue #10783 — two modules' same-named records/enums
// are ONE runtime type identity, and a function value at an IMPORTED
// member's `Object` formal answers `is string` = True.
//
// THE DEFECT (1): the record/enum/choice runtime type descriptor was minted
// as `btd$<unqualified simple name>` (src/codegen/LlvmBackend_Setup.cpp,
// the `setupBoxDescriptors` pass), with LinkOnceODR linkage for a public
// non-generic type. Two modules that each declare a type named `Named`
// therefore minted the SAME global `btd$Named`, and the linker ODR-MERGED
// their two descriptors into one canonical address. `emitIsA` matches a type
// test by descriptor-POINTER equality, so the merge made two unrelated types
// one runtime identity.
//
// THE DOCUMENTS REQUIRE.
//   * spec §2.8.3 rule 3 (v0.363): "A type is identified program-wide by its
//     declaring module name, its qualified type name ..., and its generic
//     arity ... Two modules each declaring a public type of the same name
//     declare two unrelated types (distinguished in diagnostics by module
//     qualification)."
//   * spec §2.8.3 rule 4 (v0.363): "one runtime type identity — `is` tests,
//     `catch` clauses, and §19 patterns over values of the instantiation match
//     identically regardless of which artifact produced the value or performs
//     the test."
//   * spec §12.7 (v0.363): "`is T` tests whether a value is an instance of
//     `T`" — by the value's OWN runtime type.
//
// THE DEFECT (2): a FUNCTION VALUE passed to an IMPORTED member's `Object`
// formal reached the callee as the closure CELL BASE, whose word 0 is the
// closure's code pointer, instead of the cell's OBJECT VIEW, whose word 0 is
// the runtime's `bz_fnval_vtable`. The runtime's `bz_obj_is_string` reads
// word 0 and finds no vtable there — which is exactly how it recognises a
// string — so `x is string` answered True for a function value, and `x as
// string` handed the cell back as a `bz_string*` (the program then
// SEGFAULTED reading it).
//
// THE DOCUMENTS REQUIRE.
//   * spec §8.1 (v0.363): "`Object` is the universal root. Every type derives
//     from it: ... with `string`, interfaces, and function types reaching
//     `Object` similarly via their reference-type heap representation."
//   * spec §12.7 *Function-typed targets* (v0.363): "A test whose target is a
//     function type ... is decided by identity of the function type ... it
//     succeeds exactly when the operand holds a function value whose own
//     function type is identical to the target's under §27.1's identity."
//
// THE ORACLE. `runAotModules` — the REAL AOT path over REAL modules: the
// library is compiled with `-c` into an artifact carrying its §2.4 metadata,
// the app is compiled with `--import` against it, both are linked natively
// and the program is executed (`runAotModules` is the multi-module member of
// the same oracle family `runAot` is; a cross-module program has no
// single-module spelling). The leak leg uses `runAotModulesChecked`, the
// checked oracle, with the program looping 201 times so a missed release
// cannot hide under the sanitizer's noise.
//
// EVERY ROW IS RED ON THE BASE. The two type-identity rows print the wrong
// ANSWERS on the base (the App's `Named` matches the library's); the
// function-value rows print "True" for `is string` on the base, and the
// `as string` row SEGFAULTS there (the closure is handed back as a string).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

// The library: a record `Named`, an enum `Color`, and the members that ask
// the questions the App asks from the other side of the boundary.
const char kLib[] =
    "module ML; import System; "
    "public record Named(N: string, K: int); "
    "public record Box<T>(V: T); "
    "public enum Color Red, Green; end Color; "
    "public class MN "
    "  public static method IsNamed(x: Object): bool return x is Named; end IsNamed; "
    "  public static method AsNamed(x: Object): string "
    "    var n := x as Named; "
    "    if n <> null then return n.N + \"/\" + n.K.ToString(); end if; "
    "    return \"null\"; "
    "  end AsNamed; "
    "  public static method CaseNamed(x: Object): string "
    "    return (case x of var n: Named => \"lib\", _ => \"other\"); "
    "  end CaseNamed; "
    "  public static method IsColor(x: Object): bool return x is Color; end IsColor; "
    "end MN; "
    "public class MG "
    "  public static method IsBox(x: Object): bool return x is Box<int>; end IsBox; "
    "  public static method MkBox(): Object return new Box<int>(1); end MkBox; "
    "end MG; "
    "public class MN2 "
    "  public static method MkNamed(): Object return new Named(\"m\", 3); end MkNamed; "
    "  public static method MkColor(): Object return Color.Green; end MkColor; "
    "end MN2; "
    "public class M "
    "  public static method IsStr(x: Object): bool return x is string; end IsStr; "
    "  public static method AsStr(x: Object): string "
    "    var s := x as string; "
    "    if s <> null then return s; end if; "
    "    return \"null\"; "
    "  end AsStr; "
    "  public static method IsFnInt(x: Object): bool return x is (int) -> int; end IsFnInt; "
    "  public static method IsFnStr(x: Object): bool return x is (string) -> int; end IsFnStr; "
    "end M; ";

// The App declares its OWN `Named`, its OWN `Box<T>` and its OWN `Color` —
// the types §2.8.3 rule 3 makes unrelated to the library's.
const char kAppDecl[] =
    "public record Named(Z: int); "
    "public record Box<T>(V: T); "
    "public enum Color Red, Green; end Color; ";

std::string appSource(const std::string& body) {
    return "module App; import System; import ML;\n" + std::string(kAppDecl) +
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runApp(const std::string& body) {
    return bezel::test::runAotModules(
        {ModuleSource{"ML", kLib}, ModuleSource{"App", appSource(body)}},
        "App");
}

JitResult runAppChecked(const std::string& body) {
    return bezel::test::runAotModulesChecked(
        {ModuleSource{"ML", kLib}, ModuleSource{"App", appSource(body)}},
        "App");
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// §2.8.3 rule 3 / rule 4 / §12.7: the App's `Named` and the library's `Named`
// are two unrelated types, so neither answers the other's type test. The
// library's `Named` DOES answer the App's `ML.Named` test, and the App's
// `Named` DOES answer the App's own `Named` test — the identity follows the
// VALUE, not the spelling.
//
//   MN.IsNamed(appNamed)  -> False   (the library's test over the App's value)
//   MN.AsNamed(appNamed)  -> null    (the library's cast over the App's value)
//   MN.CaseNamed(appNamed)-> other   (the library's pattern over the App's value)
//   libNamed is Named     -> False   (the App's test over the library's value)
//   libNamed is ML.Named  -> True    (the App's test of the library's own type)
//   case libNamed of Named-> other   (the App's pattern over the library's value)
//   case libNamed of ML.Named -> lib (the App's pattern of the library's type)
BEZEL_TEST(cross_module_same_named_type_identity_10783,
           same_named_records_do_not_cross_match_spec_2_8_3_rule_3) {
    JitResult r = runApp(
        "var o: Object := new Named(1); "
        "Console.WriteLine(MN.IsNamed(o)); "
        "Console.WriteLine(MN.AsNamed(o)); "
        "Console.WriteLine(MN.CaseNamed(o)); "
        "var p := MN2.MkNamed(); "
        "Console.WriteLine(p is Named); "
        "Console.WriteLine(p is ML.Named); "
        "Console.WriteLine((case p of var n: Named => \"app\", _ => \"other\")); "
        "Console.WriteLine((case p of var n: ML.Named => \"lib\", _ => \"other\")); ");
    ranWith(r,
            "False\nnull\nother\nFalse\nTrue\nother\nlib\n");
}

// §2.8.3 rule 3 / rule 4 / §12.7: the same, for an ENUM — the enum's
// descriptor is minted by the same pass as the record's.
BEZEL_TEST(cross_module_same_named_type_identity_10783,
           same_named_enums_do_not_cross_match_spec_2_8_3_rule_3) {
    JitResult r = runApp(
        "var e: Object := Color.Green; "
        "Console.WriteLine(MN.IsColor(e)); "
        "var q := MN2.MkColor(); "
        "Console.WriteLine(q is Color); "
        "Console.WriteLine(q is ML.Color); ");
    ranWith(r, "False\nFalse\nTrue\n");
}

// §2.8.3 rule 3 / rule 4: the same, for a GENERIC record — the
// per-instantiation descriptor (`td$<R>`) is minted by its own pass, with the
// same unqualified-name weakness the non-generic descriptor had.
//
//   MG.IsBox(appBox) -> False   (the library's Box<int> over the App's value)
//   libBox is Box<int>  -> False (the App's Box<int> over the library's value)
//   libBox is ML.Box<int> -> True (the App's test of the library's type)
BEZEL_TEST(cross_module_same_named_type_identity_10783,
           same_named_generic_records_do_not_cross_match_spec_2_8_3_rule_3) {
    JitResult r = runApp(
        "var o: Object := new Box<int>(2); "
        "Console.WriteLine(MG.IsBox(o)); "
        "var p := MG.MkBox(); "
        "Console.WriteLine(p is Box<int>); "
        "Console.WriteLine(p is ML.Box<int>); ");
    ranWith(r, "False\nFalse\nTrue\n");
}

// §8.1 / §12.7 *Function-typed targets*: a function value at an imported
// member's `Object` formal is not a string, and its own function type is
// still the one it was formed at — read from the object view's word 1.
//
//   M.IsStr(f)   -> False   (the function value is not a string)
//   M.IsFnInt(f) -> True    (formed at (int) -> int)
//   M.IsFnStr(f) -> False   (not (string) -> int)
//
// On the base the first answer is True (the cell base's word 0 is the code
// pointer, which `bz_obj_is_string` reads as a string).
BEZEL_TEST(cross_module_same_named_type_identity_10783,
           function_value_at_imported_object_formal_type_test_spec_8_1_12_7) {
    JitResult r = runApp(
        "var f := lambda(n: int): int => n + 1; "
        "Console.WriteLine(M.IsStr(f)); "
        "Console.WriteLine(M.IsFnInt(f)); "
        "Console.WriteLine(M.IsFnStr(f)); ");
    ranWith(r, "False\nTrue\nFalse\n");
}

// §17.4 / §8.6: the cast of the same value at the same formal is a FAILED
// cast — null — not the closure handed back as a `bz_string*`. On the base
// the program SEGFAULTED here (the closure's word 0 read as a string's data
// pointer, and the program then read the cell as a string).
BEZEL_TEST(cross_module_same_named_type_identity_10783,
           function_value_at_imported_object_formal_as_string_spec_8_1) {
    JitResult r = runApp(
        "var f := lambda(n: int): int => n + 1; "
        "Console.WriteLine(M.AsStr(f)); ");
    ranWith(r, "null\n");
}

// The leak leg: 201 iterations of the FUNCTION-VALUE crossing, under the
// checked oracle (ASan/LSan), so a missed release cannot hide under the
// sanitizer's noise. The program's own answers are asserted too — the row is
// RED on the base for the wrong ANSWERS as well (`is string` answers True
// there, so the "z" line appears and the "y" line does not).
//
// The record shapes are NOT in this row: a §8.6 BOX minted in a loop is the
// pre-existing #2876/#2952 leak family (measured on the base as well), so
// pinning "no leak" over them would pin a defect this issue does not own.
// The function value's own cell is released at the iteration's scope end, and
// the row pins that.
BEZEL_TEST(cross_module_same_named_type_identity_10783,
           repeated_function_value_crossing_is_leak_free_spec_28_9) {
    JitResult r = runAppChecked(
        "var i := 0; "
        "while i < 201 do "
        "  var f := lambda(n: int): int => n + 1; "
        "  if M.IsStr(f) then Console.WriteLine(\"z\"); end if; "
        "  if M.IsFnInt(f) then Console.WriteLine(\"y\"); end if; "
        "  i += 1; "
        "end; "
        "Console.WriteLine(\"done\"); ");
    std::string want;
    for (int i = 0; i < 201; ++i) want += "y\n";
    want += "done\n";
    ranWith(r, want);
    assertNoLeak(r);
}
