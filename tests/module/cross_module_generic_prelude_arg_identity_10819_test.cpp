// Regression rows for issue #10819 — the runtime type IDENTITY of a generic
// INSTANTIATED AT A PRELUDE TYPE is one program-wide.
//
// THE DEFECT (#10819). The per-monomorphization runtime type descriptor of a
// constructed generic (`Emitter::instanceDescriptorFor`,
// `src/codegen/LlvmBackend_Setup.cpp`) is a PROGRAM-WIDE `linkonce_odr`
// global whose NAME is its runtime identity: the exporter and every importer
// compute the same name, the linker merges the copies into one address, and
// the `is` / `as` / `catch` / §19 tests compare addresses.
//
// The name was built with `mangleTypeRefForSymbol`, which renders a DECLARED
// type through `mangledTypeName` — i.e. it qualifies the type with the module
// that DECLARES it. A synthesized PRELUDE type (`DayOfWeek`, `FileMode`,
// `SeekOrigin`, … — stdlib §2.5 / §7.1 / §7.2) is INJECTED into EVERY
// module (`src/driver/Driver.cpp`'s `injectStdlibPrelude`), and each copy is
// declared in the module that happens to carry it, so the ONE prelude type got a
// DIFFERENT descriptor in every module. `descriptorGlobalName`
// (#10783 round 1) had already given a prelude HEAD a module-INDEPENDENT
// name, but the descriptor's type ARGUMENTS were not covered — and the head of
// `Gen<DayOfWeek>` is `Gen`, a USER type.
//
// MEASURED on the base (the parent of the fix, `40811f90f^`), two REAL
// modules:
//
//     lib.o : V td$ML.Gen.1_ML.DayOfWeek
//     prog  : V td$ML.Gen.1_App.DayOfWeek      <-- a SECOND, different global
//
// so the two modules disagreed about the runtime identity of ONE
// instantiation, and the App's `x is Gen<DayOfWeek>` over the library's value
// answered `False` — SILENTLY (the program still exited 0).
//
// THE FIX is `40811f90f` (fix #10826, §12.7 / §2.8.3 rule 3, v0.363): the
// descriptor's program-wide name is spelled with `typeIdentitySpelling` —
// the INJECTIVE spelling #10833 (c7eb8df14) gave the itab key and the
// per-instantiation box vtable. `typeIdentitySpelling` spells a synthesized
// PRELUDE type MODULE-INDEPENDENTLY (`%p.DayOfWeek` — `descriptorGlobalName`'s
// convention, #10783 round 1) and a USER type by its declaring module, so the
// one prelude type has ONE descriptor program-wide.
//
// MEASURED on the tip (`r30-c1`), the SAME two REAL modules:
//
//     lib.o : V td$ML.Gen.1<%p.DayOfWeek>
//     prog  : V td$ML.Gen.1<%p.DayOfWeek>      <-- ONE symbol, as it must be
//
// (the staged spelling of the fix — `typeIdentitySpelling`'s `<…>` form; the
// name is an implementation detail, the RUNTIME IDENTITY the rows below pin
// is the contract).
//
// The same change is INJECTIVE over the arguments, so the sibling defect
// #10826 (`Q?` against a record NAMED `Qn`) is closed by it too — row 5 below
// pins that shape as well.
//
// THE DOCUMENTS REQUIRE.
//   * spec §2.8.3 rule 3 (v0.363): "A type is identified program-wide by its
//     declaring module name, its qualified type name ..., and its generic
//     arity; a constructed generic type is identified by its generic's
//     identity plus the identities of its arguments."
//   * spec §2.8.3 rule 4 (v0.363): "one runtime type identity — `is` tests,
//     `catch` clauses, and §19 patterns over values of the instantiation match
//     identically regardless of which artifact produced the value or performs
//     the test."
//   * spec §12.7 (v0.363): "`is T` tests whether a value is an instance of
//     `T`."
//   * stdlib §2.5 (v0.363): the stdlib declares exactly ONE `DayOfWeek`.
//
// THE ORACLE. `runAotModules` — the REAL AOT path over REAL modules: the
// library is compiled with `-c` into an artifact carrying its §2.4 metadata,
// the app is compiled with `--import` against it, both are linked natively and
// the program is executed.
//
// EVERY ROW BELOW IS RED ON THE BASE (`40811f90f^`). The App's `is`/`as` over
// the library's value, the library's `is`/`as` over the App's value, a SECOND
// prelude type and a NESTED instantiation all answer wrongly there.

#include "driver/Driver.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

namespace fs = std::filesystem;

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// ---------------------------------------------------------------------------
// Row 1 — the App asks about the LIBRARY's value.
//
// The library declares the generic `Gen<T>` and mints a `Gen<DayOfWeek>`
// (the stdlib prelude enum). The App asks the three questions §12.7 and
// §2.8.3 rule 4 name: the `is` test, the library's own `is` test over its
// own value, and the `as` cast (in both directions).
//
// On the base the App's `is` answers `False` and its `as` answers `null`.
// ---------------------------------------------------------------------------

const char kLibDay[] =
    "module ML; import System; "
    "public record Gen<T>(V: T); "
    "public class ML2 "
    "  public static method Mk(): Object return new Gen<DayOfWeek>(DayOfWeek.Friday); end Mk; "
    "  public static method Is(x: Object): bool return x is Gen<DayOfWeek>; end Is; "
    "  public static method As(x: Object): string "
    "    var g := x as Gen<DayOfWeek>; "
    "    if g <> null then return \"cast-ok\"; end if; "
    "    return \"cast-null\"; "
    "  end As; "
    "end ML2; ";

const char kAppDay[] =
    "module App; import System; import ML; "
    "public class Program "
    "  public static method Main(): int "
    "    var v := ML2.Mk(); "
    "    Console.WriteLine(v is Gen<DayOfWeek>); "
    "    Console.WriteLine(ML2.Is(v)); "
    "    Console.WriteLine(ML2.As(v)); "
    "    var g := v as Gen<DayOfWeek>; "
    "    if g <> null then "
    "      Console.WriteLine(\"app-cast-ok\"); "
    "    else "
    "      Console.WriteLine(\"app-cast-null\"); "
    "    end if; "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// Row 2 — the LIBRARY asks about the APP's value (the other direction).
//
// The App constructs the `Gen<DayOfWeek>` itself and hands it to the library,
// which asks the same questions. On the base the library's `is` answers
// `False` and its `as` answers `null`.
// ---------------------------------------------------------------------------

const char kLibReverse[] =
    "module ML; import System; "
    "public record Gen<T>(V: T); "
    "public class ML2 "
    "  public static method Is(x: Object): bool return x is Gen<DayOfWeek>; end Is; "
    "  public static method As(x: Object): string "
    "    var g := x as Gen<DayOfWeek>; "
    "    if g <> null then return \"cast-ok\"; end if; "
    "    return \"cast-null\"; "
    "  end As; "
    "end ML2; ";

const char kAppReverse[] =
    "module App; import System; import ML; "
    "public class Program "
    "  public static method Main(): int "
    "    var v: Object := new Gen<DayOfWeek>(DayOfWeek.Friday); "
    "    Console.WriteLine(v is Gen<DayOfWeek>); "
    "    Console.WriteLine(ML2.Is(v)); "
    "    Console.WriteLine(ML2.As(v)); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// Row 3 — a SECOND prelude type (`FileMode`, stdlib §7.2), so the row is not
// a one-off spelling.
//
// On the base the App's `is` answers `False`.
// ---------------------------------------------------------------------------

const char kLibFileMode[] =
    "module ML; import System; "
    "public record Gen<T>(V: T); "
    "public class ML2 "
    "  public static method Mk(): Object return new Gen<FileMode>(FileMode.Create); end Mk; "
    "  public static method Is(x: Object): bool return x is Gen<FileMode>; end Is; "
    "end ML2; ";

const char kAppFileMode[] =
    "module App; import System; import ML; "
    "public class Program "
    "  public static method Main(): int "
    "    var v := ML2.Mk(); "
    "    Console.WriteLine(v is Gen<FileMode>); "
    "    Console.WriteLine(ML2.Is(v)); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// Row 4 — a NESTED instantiation: `Gen<Gen<DayOfWeek>>`. The prelude type is
// two levels down, so the descriptor's argument spelling must recurse.
//
// On the base the App's `is` answers `False`.
// ---------------------------------------------------------------------------

const char kLibNested[] =
    "module ML; import System; "
    "public record Gen<T>(V: T); "
    "public class ML2 "
    "  public static method Mk(): Object "
    "    return new Gen<Gen<DayOfWeek>>(new Gen<DayOfWeek>(DayOfWeek.Friday)); "
    "  end Mk; "
    "end ML2; ";

const char kAppNested[] =
    "module App; import System; import ML; "
    "public class Program "
    "  public static method Main(): int "
    "    var v := ML2.Mk(); "
    "    Console.WriteLine(v is Gen<Gen<DayOfWeek>>); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// Row 5 — the SAME spelling change makes the descriptor's argument spelling
// INJECTIVE, which is the sibling defect #10826: a nullable argument `Q?`
// and a record named `Qn` spelled the same, so the two INSTANTIATIONS shared
// ONE runtime type identity.
//
// The shape is the CROSS-MODULE one, because that is where the collision is
// fatal: inside ONE module LLVM's own global-uniquifying suffix kept the two
// apart (`td$ML.Gen.1_ML.Qn` beside `td$ML.Gen.1_ML.Qn.2`), but across the
// module boundary the exporter's and the importer's copies of the SAME name
// are merged by the LINKER — so the importer's `is Gen<Qn>` matched a value
// of the exporter's `Gen<Q?>`.
//
// On the base this row answers `True` (the wrong answer).
// ---------------------------------------------------------------------------

const char kLibNullableArg[] =
    "module ML; import System; "
    "public record Q(V: int); "
    "public record Qn(V: int); "
    "public record Gen<T>(V: T); "
    "public class ML2 "
    "  public static method Mk(): Object return new Gen<Q?>(null); end Mk; "
    "end ML2; ";

const char kAppNullableArg[] =
    "module App; import System; import ML; "
    "public class Program "
    "  public static method Main(): int "
    "    var v := ML2.Mk(); "
    "    Console.WriteLine(v is Gen<Qn>); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// Row 6 — the same crossing 200 times under the CHECKED oracle (ASan +
// LeakSanitizer): the answer is the same every iteration and nothing leaks.
//
// The library's `Gen<T>` is a CLASS here, so the instance is released at the
// `using` scope's end and the leak leg can assert "nothing leaked"; a §8.6
// BOX returned across a module boundary is NOT released (the pre-existing
// #10194 return-position family, which this issue does not own), so the record
// shape cannot carry that assertion.
//
// On the base the count is 0 (the App's `is` never matches the library's
// value) — the row is RED there.
// ---------------------------------------------------------------------------

const char kLibDayClass[] =
    "module ML; import System; "
    "public class Gen<T> "
    "  public V: T; "
    "  public constructor(v: T) V := v; end constructor; "
    "end Gen; "
    "public class ML2 "
    "  public static method Mk(): Object "
    "    return new Gen<DayOfWeek>(DayOfWeek.Friday); "
    "  end Mk; "
    "end ML2; ";

const char kAppDayClass[] =
    "module App; import System; import ML; "
    "public class Program "
    "  public static method Main(): int "
    "    var n := 0; "
    "    for var i in 0..<200 do "
    "      using var v: Object := ML2.Mk(); "
    "      if (v is Gen<DayOfWeek>) then n := n + 1; end if; "
    "    end for; "
    "    Console.WriteLine(n); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// §2.8.3 rule 4 / §12.7: the App's `is` over the library's `Gen<DayOfWeek>`
// value is `True` (the base answers `False`), the library's `is` over its own
// value is `True`, and BOTH `as` casts succeed (the App's answers `null` on
// the base).
BEZEL_TEST(cross_module_generic_prelude_arg_identity_10819,
           generic_instantiated_at_a_prelude_type_is_one_runtime_identity_across_modules_spec_2_8_3_rule_4) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"ML", kLibDay}, ModuleSource{"App", kAppDay}}, "App");
    ranWith(r, "True\nTrue\ncast-ok\napp-cast-ok\n");
}

// §2.8.3 rule 4 / §12.7: the OTHER direction — the library's `is`/`as` over
// the App's `Gen<DayOfWeek>` value. On the base the library answers `False`
// and `cast-null`.
BEZEL_TEST(cross_module_generic_prelude_arg_identity_10819,
           generic_instantiated_at_a_prelude_type_is_one_runtime_identity_in_the_other_direction_spec_2_8_3_rule_4) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"ML", kLibReverse}, ModuleSource{"App", kAppReverse}},
        "App");
    ranWith(r, "True\nTrue\ncast-ok\n");
}

// §2.8.3 rule 4 / §12.7: the same for a SECOND prelude type (`FileMode`,
// stdlib §7.2) — the defect is not a one-off spelling.
BEZEL_TEST(cross_module_generic_prelude_arg_identity_10819,
           generic_instantiated_at_a_second_prelude_type_is_one_runtime_identity_across_modules_spec_2_8_3_rule_4) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"ML", kLibFileMode}, ModuleSource{"App", kAppFileMode}},
        "App");
    ranWith(r, "True\nTrue\n");
}

// §2.8.3 rule 4 / §12.7: a NESTED instantiation — `Gen<Gen<DayOfWeek>>` —
// so the prelude type is two levels down in the argument tree.
BEZEL_TEST(cross_module_generic_prelude_arg_identity_10819,
           nested_generic_instantiated_at_a_prelude_type_is_one_runtime_identity_across_modules_spec_2_8_3_rule_4) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"ML", kLibNested}, ModuleSource{"App", kAppNested}},
        "App");
    ranWith(r, "True\n");
}

// §2.8.3 rule 3: a NULLABLE type argument (`Q?`) is not the type named `Qn`
// — the sibling defect #10826, closed by the same injective spelling. On the
// base the two instantiations shared one runtime identity and the App's
// `is Gen<Qn>` matched the library's `Gen<Q?>` value (the base answers
// `True`).
BEZEL_TEST(cross_module_generic_prelude_arg_identity_10819,
           nullable_type_argument_is_not_a_type_named_with_an_n_suffix_spec_2_8_3_rule_3) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"ML", kLibNullableArg},
         ModuleSource{"App", kAppNullableArg}},
        "App");
    ranWith(r, "False\n");
}

// §2.8.3 rule 4 / §12.7: the same crossing 200 times under the checked
// oracle (ASan + LeakSanitizer) — the answer is the same every iteration and
// nothing leaks. On the base the count is 0 (the `is` never matches), so the
// row is RED there.
BEZEL_TEST(cross_module_generic_prelude_arg_identity_10819,
           prelude_argument_crossing_200x_no_leak_spec_2_8_3_rule_4) {
    JitResult r = bezel::test::runAotModulesChecked(
        {ModuleSource{"ML", kLibDayClass}, ModuleSource{"App", kAppDayClass}},
        "App");
    ranWith(r, "200\n");
    assertNoLeak(r);
}
