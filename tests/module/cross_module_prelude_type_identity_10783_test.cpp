// Regression rows for issue #10783 — fix-forward round 1 (the review's F1):
// the STDLIB PRELUDE types are ONE type program-wide, so their runtime type
// descriptors keep a MODULE-INDEPENDENT name, while a USER type's descriptor
// carries its declaring module.
//
// THE DEFECT. #10783 renamed a record/enum/choice's runtime type descriptor
// so that two modules' same-named USER types keep two runtime identities
// (§2.8.3 rule 3): the descriptor's global name went from `btd$<simple name>`
// to `btd$<module>.<name>`, and the per-instantiation descriptor's from
// `td$<readable>` to `td$<module>.<name>...`.
//
// The rename also hit the STDLIB PRELUDE types — `DateTimeKind`, `DayOfWeek`,
// `FileAccess`, `FileMode`, `SeekOrigin` and the generic choice `Result<T, E>`.
// A prelude declaration is INJECTED into EVERY module (`Driver.cpp`'s
// `injectStdlibPrelude`), and `SymbolCollection::collectTypeDecl` sets a
// type's `moduleName` to the module that happens to carry the copy — never to
// the prelude's own declaring module — so a module-qualified name gave the
// prelude's copies DIFFERENT symbols, and the prelude type lost its ONE
// program-wide runtime type identity.
//
// MEASURED on the first #10783 commit: a cross-module `x is DateTimeKind`
// answered `False` where §2.8.3 rule 4 requires `True`; the `as` cast
// answered `null`; the §19 `case` took the wrong arm. The program still exited
// 0 — a SILENT regression.
//
// THE DOCUMENTS REQUIRE.
//   * spec §2.8.3 rule 3 (v0.363): "A type is identified program-wide by its
//     declaring module name, its qualified type name ..., and its generic
//     arity ...".
//   * spec §2.8.3 rule 4 (v0.363): "one runtime type identity — `is` tests,
//     `catch` clauses, and §19 patterns over values of the instantiation match
//     identically regardless of which artifact produced the value or performs
//     the test."
//   * spec §12.7 (v0.363): "`is T` tests whether a value is an instance of `T`".
//
// THE ORACLE. `runAotModules` — the REAL AOT path over REAL modules: the
// library is compiled with `-c` into an artifact carrying its §2.4 metadata,
// the app is compiled with `--import` against it, both are linked natively and
// the program is executed. The one row that is about a LINKER SYMBOL (the
// prelude generic CHOICE, whose cross-module use does not compile at all —
// the review's pre-existing D2) reads the two objects' symbol tables with
// `nm`, which is where the defect is visible at all.
//
// EVERY PRELUDE ROW IS RED ON THE FIRST #10783 COMMIT. The App's `is` over the
// library's value answers `False` there, the library's `is` over the App's
// value answers `False`, the library's `as` answers `null` and the library's
// §19 pattern takes the `_` arm. The DIAMOND and the GENERIC-RECORD rows are
// the fix's OWN improvements: they are green on the first #10783 commit, and
// they are here so that a fix-forward cannot silently undo them.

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

// ---------------------------------------------------------------------------
// The PRELUDE ENUM rows.
//
// The library hands the App a value of the prelude enum and asks the questions
// from the other side of the boundary; the App does the same in reverse. A
// prelude enum is ONE type program-wide, so BOTH directions must answer
// `True`.
// ---------------------------------------------------------------------------

// The library: a static method that mints a value of the PRELUDE enum `name`
// (member `member`), and the three questions the App asks about it.
std::string preludeLib(const std::string& name, const std::string& member) {
    return "module ML; import System; "
           "public class PE "
           "  public static method Mk(): Object return " + name + "." + member +
           "; end Mk; "
           "  public static method Is(x: Object): bool return x is " + name +
           "; end Is; "
           "  public static method As(x: Object): string "
           "    var k := x as " + name + "; "
           "    if k <> null then return \"cast-ok\"; end if; "
           "    return \"cast-null\"; "
           "  end As; "
           "  public static method Case(x: Object): string "
           "    return (case x of var k: " + name + " => \"hit\", _ => \"other\"); "
           "  end Case; "
           "end PE; ";
}

// The App: the same six questions, in both directions.
//
//   1. the App's `is` over the LIBRARY's value   -> True
//   2. the LIBRARY's `is` over its own value      -> True
//   3. the LIBRARY's `is` over the APP's value     -> True
//   4. the LIBRARY's `as` over the APP's value     -> cast-ok
//   5. the LIBRARY's §19 case over the APP's value -> hit
//   6. the LIBRARY's `as` over its own value      -> cast-ok
//   7. the LIBRARY's §19 case over its own value  -> hit
std::string preludeApp(const std::string& name, const std::string& member) {
    return "module App; import System; import ML; "
           "public class Program "
           "  public static method Main(): int "
           "    var libValue := PE.Mk(); "
           "    Console.WriteLine(libValue is " + name + "); "
           "    Console.WriteLine(PE.Is(libValue)); "
           "    var appValue := " + name + "." + member + "; "
           "    Console.WriteLine(PE.Is(appValue)); "
           "    Console.WriteLine(PE.As(appValue)); "
           "    Console.WriteLine(PE.Case(appValue)); "
           "    Console.WriteLine(PE.As(libValue)); "
           "    Console.WriteLine(PE.Case(libValue)); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

// The seven answers, in the order the App prints them.
const char kPreludeAnswers[] = "True\nTrue\nTrue\ncast-ok\nhit\ncast-ok\nhit\n";

JitResult runPreludeEnum(const std::string& name, const std::string& member) {
    return bezel::test::runAotModules(
        {ModuleSource{"ML", preludeLib(name, member)},
         ModuleSource{"App", preludeApp(name, member)}},
        "App");
}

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

// ---------------------------------------------------------------------------
// The DIAMOND row (the review's F3) and the GENERIC-RECORD row.
//
// The diamond: `App` imports `Mid` and `Other`; both import `Base`; `App`
// never imports `Base`. `Base`'s `Named` is ONE type (§2.8.3 rule 4), so both
// arms' tests over a `Base.Named` value must answer `True`. `Mid` declares its
// OWN `Named` too — that is the shape that broke on the base (the base's
// `btd$Named` collided inside `Mid.o` and LLVM uniquified `Mid`'s copy of
// `Base.Named`'s descriptor to `btd$Named.2`).
// ---------------------------------------------------------------------------

const char kDiamondBase[] =
    "module Base; import System; "
    "public record Named(N: string, K: int); "
    "public class B "
    "  public static method MkNamed(): Object return new Named(\"base\", 1); end MkNamed; "
    "end B; ";

const char kDiamondMid[] =
    "module Mid; import System; import Base; "
    "public record Named(N: string, K: int); "
    "public class MidQ "
    "  public static method IsNamed(x: Object): bool return x is Named; end IsNamed; "
    "  public static method MkNamed(): Object return new Named(\"mid\", 2); end MkNamed; "
    "  public static method IsBaseNamed(x: Object): bool return x is Base.Named; end IsBaseNamed; "
    "  public static method MkBaseNamed(): Object return new Base.Named(\"base\", 1); end MkBaseNamed; "
    "end MidQ; ";

const char kDiamondOther[] =
    "module Other; import System; import Base; "
    "public class OtherQ "
    "  public static method IsBaseNamed(x: Object): bool return x is Base.Named; end IsBaseNamed; "
    "  public static method MkBaseNamed(): Object return new Base.Named(\"base\", 1); end MkBaseNamed; "
    "end OtherQ; ";

const char kDiamondApp[] =
    "module App; import System; import Mid; import Other; "
    "public class Program "
    "  public static method Main(): int "
    "    var o := OtherQ.MkBaseNamed(); "
    "    Console.WriteLine(MidQ.IsBaseNamed(o)); "
    "    Console.WriteLine(OtherQ.IsBaseNamed(o)); "
    "    var m := MidQ.MkBaseNamed(); "
    "    Console.WriteLine(MidQ.IsBaseNamed(m)); "
    "    Console.WriteLine(OtherQ.IsBaseNamed(m)); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// The GENERIC-RECORD row: two modules' same-named `Box<T>` over four type
// ARGUMENTS — a primitive (`long`), a float (`double`), a `string` and a
// RECORD (`Payload`). §2.8.3 rule 3 makes the two `Box<T>`s unrelated types,
// and the record ARGUMENT is part of the instantiation's identity, so
// `Box<Payload>` is as distinct from `Box<Payload>`-in-the-other-module as
// `Box<long>` is.
// ---------------------------------------------------------------------------

const char kGenericLib[] =
    "module ML; import System; "
    "public record Box<T>(V: T); "
    "public record Payload(P: int); "
    "public class MG "
    "  public static method IsBoxI(x: Object): bool return x is Box<int>; end IsBoxI; "
    "  public static method IsBoxL(x: Object): bool return x is Box<long>; end IsBoxL; "
    "  public static method IsBoxD(x: Object): bool return x is Box<double>; end IsBoxD; "
    "  public static method IsBoxS(x: Object): bool return x is Box<string>; end IsBoxS; "
    "  public static method IsBoxP(x: Object): bool return x is Box<Payload>; end IsBoxP; "
    "  public static method MkBox(): Object return new Box<int>(1); end MkBox; "
    "end MG; ";

const char kGenericApp[] =
    "module App; import System; import ML; "
    "public record Box<T>(V: T); "
    "public record Payload(P: int); "
    "public class Program "
    "  public static method Main(): int "
    "    var g: Object := new Box<int>(2); "
    "    Console.WriteLine(MG.IsBoxI(g)); "
    "    var gb := MG.MkBox(); "
    "    Console.WriteLine(gb is Box<int>); "
    "    Console.WriteLine(gb is ML.Box<int>); "
    "    var gl: Object := new Box<long>(2); "
    "    Console.WriteLine(MG.IsBoxL(gl)); "
    "    var gd: Object := new Box<double>(2); "
    "    Console.WriteLine(MG.IsBoxD(gd)); "
    "    var gs: Object := new Box<string>(\"a\"); "
    "    Console.WriteLine(MG.IsBoxS(gs)); "
    "    var gp: Object := new Box<Payload>(new Payload(1)); "
    "    Console.WriteLine(MG.IsBoxP(gp)); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ---------------------------------------------------------------------------
// The SYMBOL row: the prelude generic CHOICE `Result<T, E>`.
//
// The choice is INJECTED into every module, so every module's object carries
// a descriptor for it — but a cross-module program that actually USES the
// choice does not compile at all (the review's pre-existing D2: the choice's
// `Ok` constructor lowers to a mismatched `ret`). The defect is therefore
// measured where it is visible: in the two objects' LINKER SYMBOL tables.
//
// The prelude's descriptor must carry a MODULE-INDEPENDENT name in BOTH
// objects (`btd$Result`), while a USER type's descriptor keeps its declaring
// module (`btd$ML.Named` in the library, `btd$App.Named` in the app) — the
// two rules are what the fix-forward's split encodes.
// ---------------------------------------------------------------------------

const char kSymLib[] =
    "module ML; import System; "
    "public record Named(N: string, K: int); "
    "public class B "
    "  public static method IsOk(x: Object): bool return x is Result<int,string>; end IsOk; "
    "  public static method Mk(): Object return new Named(\"m\", 1); end Mk; "
    "end B; ";

const char kSymApp[] =
    "module App; import System; import ML; "
    "public record Named(Z: int); "
    "public class Program "
    "  public static method IsOk(x: Object): bool return x is Result<int,string>; end IsOk; "
    "  public static method Main(): int "
    "    Console.WriteLine(IsOk(new Named(1))); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// Every symbol name an object file carries (the `nm` output line's last
// whitespace-separated token).
std::set<std::string> nmSymbolNames(const std::string& objPath) {
    std::set<std::string> out;
    std::string cmd = "nm " + objPath + " 2>/dev/null";
    FILE* fp = popen(cmd.c_str(), "r");
    if (!fp) return out;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        std::size_t end = line.find_last_not_of(" \t");
        if (end == std::string::npos) continue;
        std::size_t start = line.find_last_of(" \t", end);
        if (start == std::string::npos) continue;
        out.insert(line.substr(start + 1, end - start));
    }
    pclose(fp);
    return out;
}

// The names of the `btd$`-prefixed symbols that mention `needle`.
std::set<std::string> boxDescriptorNames(const std::set<std::string>& syms,
                                          const std::string& needle) {
    std::set<std::string> out;
    for (const std::string& s : syms) {
        if (s.rfind("btd$", 0) != 0) continue;
        if (s.find(needle) != std::string::npos) out.insert(s);
    }
    return out;
}

}  // namespace

// §2.8.3 rule 4 / §12.7: the stdlib prelude enum `DateTimeKind` (stdlib §2.5)
// is ONE type program-wide, so the App's `is` over the library's value and
// the library's `is` over the App's value BOTH answer `True`, the `as` cast
// succeeds in both directions and the §19 pattern takes its type arm in both
// directions.
//
// On the first #10783 commit this row answers
// `False|True|False|cast-null|other|cast-ok|hit` — the App's `is` over the
// library's value is `False`, and the library's `is`/`as`/`case` over the
// App's value all miss.
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           prelude_enum_date_time_kind_is_one_type_across_modules_spec_2_8_3_rule_4) {
    JitResult r = runPreludeEnum("DateTimeKind", "Utc");
    ranWith(r, kPreludeAnswers);
}

// §2.8.3 rule 4 / §12.7: the same, for the prelude enum `DayOfWeek`
// (stdlib §2.5).
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           prelude_enum_day_of_week_is_one_type_across_modules_spec_2_8_3_rule_4) {
    JitResult r = runPreludeEnum("DayOfWeek", "Monday");
    ranWith(r, kPreludeAnswers);
}

// §2.8.3 rule 4 / §12.7: the same, for the prelude enum `FileAccess`
// (stdlib §7.2).
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           prelude_enum_file_access_is_one_type_across_modules_spec_2_8_3_rule_4) {
    JitResult r = runPreludeEnum("FileAccess", "ReadWrite");
    ranWith(r, kPreludeAnswers);
}

// §2.8.3 rule 4 / §12.7: the same, for the prelude enum `FileMode`
// (stdlib §7.1).
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           prelude_enum_file_mode_is_one_type_across_modules_spec_2_8_3_rule_4) {
    JitResult r = runPreludeEnum("FileMode", "Create");
    ranWith(r, kPreludeAnswers);
}

// §2.8.3 rule 4 / §12.7: the same, for the prelude enum `SeekOrigin`
// (stdlib §7.1).
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           prelude_enum_seek_origin_is_one_type_across_modules_spec_2_8_3_rule_4) {
    JitResult r = runPreludeEnum("SeekOrigin", "End");
    ranWith(r, kPreludeAnswers);
}

// §2.8.3 rule 3 / rule 4: the prelude GENERIC CHOICE `Result<T, E>` (stdlib
// §2.20) is ONE type program-wide, so its runtime descriptor must carry a
// MODULE-INDEPENDENT name — the same name in every module's object — so the
// copies the linker merges into one address are the copies of ONE type.
//
// The USER record `Named` is the other half of the split: its descriptor
// carries its declaring module (`btd$ML.Named` / `btd$App.Named`), so two
// modules' same-named user types keep two runtime identities.
//
// The choice's cross-module USE does not compile at all (the review's
// pre-existing D2), so this row reads the two objects' symbol tables — where
// the defect is visible — instead of running a program. Each module
// REFERENCES the choice (an `is Result<int,string>` test), because a module
// that never mentions the choice does not emit its descriptor at all (the
// global is internal and unreferenced, so it is dead-stripped).
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           prelude_generic_choice_descriptor_name_is_module_independent_spec_2_8_3_rule_4) {
    const fs::path dir = wtScratchDir("wt-10783-prelude-syms");
    const std::string libSrc = (dir / "lib.bzl").string();
    const std::string libObj = (dir / "lib.o").string();
    const std::string appSrc = (dir / "app.bzl").string();
    const std::string appObj = (dir / "app.o").string();
    {
        std::ofstream out(libSrc);
        out << kSymLib;
        std::ofstream out2(appSrc);
        out2 << kSymApp;
    }

    bezel::Driver driver;
    bezel::CompileResult rl = driver.compileObject(libSrc, libObj);
    BEZEL_EXPECT_TRUE(rl.success);
    if (!rl.success) return;
    std::vector<bezel::Dependency> deps;
    bezel::Dependency dep;
    dep.metadataPath = libObj;
    dep.objectPath = libObj;
    deps.push_back(dep);
    bezel::CompileResult ra = driver.compileObject(appSrc, appObj, deps);
    BEZEL_EXPECT_TRUE(ra.success);
    if (!ra.success) return;

    const std::set<std::string> libSyms = nmSymbolNames(libObj);
    const std::set<std::string> appSyms = nmSymbolNames(appObj);

    // The prelude CHOICE's descriptor: the SAME, module-independent name in
    // both objects.
    const std::set<std::string> libChoice = boxDescriptorNames(libSyms, "Result");
    const std::set<std::string> appChoice = boxDescriptorNames(appSyms, "Result");
    BEZEL_EXPECT_TRUE(libChoice.count("btd$Result") == 1);
    BEZEL_EXPECT_TRUE(appChoice.count("btd$Result") == 1);
    // ... and NO module-qualified spelling of it (the first #10783 commit
    // minted `btd$ML.Result.2` in the library and `btd$App.Result.2` in the
    // app — two runtime identities for one type).
    for (const std::string& s : libChoice)
        BEZEL_EXPECT_TRUE(s == "btd$Result");
    for (const std::string& s : appChoice)
        BEZEL_EXPECT_TRUE(s == "btd$Result");

    // The USER record's descriptor: still module-qualified, so two modules'
    // same-named user types keep two runtime identities — and the app also
    // re-mints the LIBRARY's `Named` under the library's own name, so the two
    // copies of ONE type merge at link time.
    BEZEL_EXPECT_TRUE(libSyms.count("btd$ML.Named") == 1);
    BEZEL_EXPECT_TRUE(appSyms.count("btd$App.Named") == 1);
    BEZEL_EXPECT_TRUE(appSyms.count("btd$ML.Named") == 1);
    BEZEL_EXPECT_TRUE(libSyms.count("btd$Named") == 0);
    BEZEL_EXPECT_TRUE(appSyms.count("btd$Named") == 0);
}

// §2.8.3 rule 4: the DIAMOND — `App` → `Mid`/`Other` → `Base`, `App` never
// importing `Base`. `Base`'s `Named` is ONE type, so both arms' tests over a
// `Base.Named` value answer `True`. On the base this row answered
// `False|True|True|False` (the base's `btd$Named` collided inside `Mid.o`,
// whose own `Named` took the plain name); the first #10783 commit repaired
// it, and this row keeps it repaired.
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           imported_base_record_is_one_type_through_the_diamond_spec_2_8_3_rule_4) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"Base", kDiamondBase}, ModuleSource{"Mid", kDiamondMid},
         ModuleSource{"Other", kDiamondOther}, ModuleSource{"App", kDiamondApp}},
        "App");
    ranWith(r, "True\nTrue\nTrue\nTrue\n");
}

// §2.8.3 rule 3 / rule 4 / §12.7: two modules' same-named GENERIC record
// `Box<T>` over four type ARGUMENTS — `int`, `long`, `double`, `string` and a
// RECORD (`Payload`). The two `Box<T>`s are unrelated types, so the
// library's test over the App's value answers `False` for every argument; the
// App's own `Box<int>` does not match the library's value, and the QUALIFIED
// spelling reaches the library's own instantiation.
BEZEL_TEST(cross_module_prelude_type_identity_10783,
           same_named_generic_record_identity_over_four_type_arguments_spec_2_8_3_rule_3) {
    JitResult r = bezel::test::runAotModules(
        {ModuleSource{"ML", kGenericLib}, ModuleSource{"App", kGenericApp}},
        "App");
    ranWith(r,
            "False\n"   // the library's Box<int> over the App's Box<int>
            "False\n"   // the App's Box<int> over the library's Box<int>
            "True\n"    // the App's ML.Box<int> over the library's Box<int>
            "False\n"   // the library's Box<long> over the App's Box<long>
            "False\n"   // the library's Box<double> over the App's Box<double>
            "False\n"   // the library's Box<string> over the App's Box<string>
            "False\n"); // the library's Box<Payload> over the App's Box<Payload>
}
