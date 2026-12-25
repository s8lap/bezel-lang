// fix #10469 (§2.8.3 rule 3, v0.361): the SPECIALIZED vtable / descriptor /
// disposer families are named from the type's SIMPLE identifier (`ts->name`),
// not from `mangledTypeName(ts)` — the identity §2.8.3 rule 3 asks for
// ("its declaring module name, its qualified type name (including any
// enclosing-type path, §11.6 …), and its generic arity") and the identity the
// OTHER families already carry (#3543's six class-slot families, #10445's
// arity component).
//
// THE DEFECT (MEASURED on the base, `acaeb28c3`).
// The issue's own repro — ONE module, two enclosing types, each with a nested
// GENERIC class of the SAME simple name, each holding an `owned T` field (the
// `owned T` field is what makes the specialized vtable + specialized disposer
// exist) — compiles to an object whose symbol table reads:
//
//     0000000000001bb0 d vt$Box$spec0
//     0000000000001c20 d vt$Box$spec0.3
//     0000000000000e90 t bz$Box$Dispose$spec0
//     0000000000000eb0 t bz$Box$Dispose$spec0.4
//     0000000000000ea6 t bz$Box$DisposeCore$spec0
//     0000000000000ec6 t bz$Box$DisposeCore$spec0.5
//
// The `.3` / `.4` / `.5` are LLVM's AUTO-UNIQUE suffix: the two types' names
// COLLIDED and only the auto-unique keeps them apart.
//
// THE IMPACT IS NOT "BENIGN-BY-ACCIDENT" (the issue's own verdict), and this
// file is where that verdict is corrected. The issue measured ONE module. In
// TWO modules the collision is a MEMORY-SAFETY bug, because one of the sites
// RESOLVES a function BY NAME: `buildImportedGenericVtable` looks the
// specialized core disposer up with
//
//     module_->getFunction("bz$" + ts->name + "$DisposeCore" + suffix)
//
// and the importer mints BOTH `LibA.Box<T>`'s and `LibB.Box<T>`'s core
// disposer under the SAME name `bz$Box$DisposeCore$spec0` — LLVM auto-uniques
// the second to `bz$Box$DisposeCore$spec0.5` — so the NAME LOOKUP for
// `LibB.Box` finds `LibA.Box`'s core and binds it to `LibB.Box`'s base slot.
// `Derived : LibB.Box<int>` (layout `{vtable, disposed, i32}`) then runs
// `LibA.Box`'s core (layout `{vtable, disposed, ptr}`), which reads a `ptr`
// field the object does not have: an AddressSanitizer heap-buffer-overflow,
// MEASURED (READ of size 8, `bz$Box$DisposeCore$spec0` called from
// `bz$App3.Derived$DisposeCore`).
//
// So the fix has TWO halves that must move together:
//   * the MINT sites (the specialized vtable, the private descriptor, the
//     specialized disposer / reclaim / base-core), and
//   * the NAME LOOKUP that resolves a core disposer by name — the lookup MUST
//     mint exactly the string the mint site mints, or `disposerCoreFns_[ts]`
//     silently stays EMPTY and the base-dispose chain breaks.
//
// THE ORACLE.
//   * ROWS 1-3 — the emitted SYMBOL NAME (the issue's own `nm` measurement):
//     each family's name carries the owning type's qualified name, the bare
//     simple-name spelling is GONE, and no LLVM auto-unique `.N` tail
//     follows (a `.N` is the collision, visible).
//   * ROW 4 — the issue's repro, BEHAVIOURALLY, under the ASan leg
//     (defence in depth: the one-module form is behaviourally clean on the
//     base, which is why the issue called it benign).
//   * ROW 5 — the issue's repro ACROSS MODULES, under the ASan leg: RED on
//     the base (the heap-buffer-overflow above), GREEN with the fix.
//
// THE PROGRAMS ARE SPELLED FOR §7.9 (v0.361) AND §28.3 (v0.361), NOT FOR THE
// ISSUE'S 2026-11 TEXT. The issue's literal repro spelled the constructor
// `constructor(f: T) f := f;` — which assigns the PARAMETER to itself and
// never the FIELD, so r30-c1 refuses it (§7.9: "constructor does not
// initialize non-nullable field `f`") — and spelled the boxes' `owned` field
// without a constructor to assign it. The programs below keep the SHAPE the
// rows depend on — two same-named nested generic classes, each holding an
// `owned` field, and the cross-module pair with DIFFERENT layouts — and spell
// it `constructor(owned f: T) this.f := f;` at a CLASS-typed argument (under
// §28.1 the `owned` marker of a bare type parameter is erased at a primitive
// substitution, so a class-typed argument is what keeps the field a
// REFERENCE).
//
// REVERT PROOF (FAIL-WITHOUT). `git checkout r30-c1 -- src/codegen/LlvmBackend_Setup.cpp
// src/codegen/LlvmBackend_Disposal.cpp` reverts every fix: rows 1-3 fail on
// the bare spelling and on the missing qualified spelling, and row 5 fails on
// the AddressSanitizer report. Row 4 is GREEN on both arms (it is the
// base-green control this suite is allowed one of).
//
// NOT IN SCOPE. `descReadableMangle`'s per-instantiation descriptors
// (`td$<I>_<T>`, e.g. `td$Box_int`) are a DIFFERENT family with a different
// fix surface (#3655); the `spec85QualifiedTypeName` string embedded in the
// private fallback descriptor is OBSERVABLE output and is not touched.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "driver/Driver.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace fs = std::filesystem;

using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

using bezel_test::wtScratchDir;

struct TempFile {
    std::string path;
    explicit TempFile(std::string p) : path(std::move(p)) {}
    ~TempFile() { std::remove(path.c_str()); }
};

void writeSource(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

// §2.4 / §2.6: `Driver::compileObject` is the dependency-producing shape (it
// embeds the module's public interface in the artifact's `.bezel.meta`
// section). No `Main` is required — §33.6, a library has no entry point.
bool compileToObject(const std::string& srcPath, const std::string& objPath,
                     const std::vector<bezel::Dependency>& deps = {}) {
    bezel::Driver driver;
    bezel::CompileResult r = driver.compileObject(srcPath, objPath, deps);
    return r.success;
}

// One `nm` line: the symbol's KIND letter ("T", "t", "U", "r", "d", …) and its
// NAME. The name is the last whitespace-separated token of the line.
struct NmSym {
    std::string kind;
    std::string name;
};

std::vector<NmSym> nmSymbols(const std::string& objPath) {
    std::vector<NmSym> out;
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
        if (start == std::string::npos) {
            out.push_back(NmSym{"", line});
            continue;
        }
        std::size_t kindEnd = line.find_last_not_of(" \t", start - 1);
        std::string kind;
        if (kindEnd != std::string::npos) {
            std::size_t kindStart = line.find_last_of(" \t", kindEnd);
            if (kindStart == std::string::npos)
                kind = line.substr(0, kindEnd + 1);
            else
                kind = line.substr(kindStart + 1, kindEnd - kindStart);
        }
        out.push_back(NmSym{kind, line.substr(start + 1, end - start)});
    }
    pclose(fp);
    return out;
}

// The names of the symbols whose name contains `needle`.
std::vector<std::string> namesWith(const std::vector<NmSym>& syms,
                                   const std::string& needle) {
    std::vector<std::string> out;
    for (const NmSym& s : syms)
        if (s.name.find(needle) != std::string::npos) out.push_back(s.name);
    return out;
}

// `name` is exactly `prefix` followed by DIGITS and nothing else — i.e. it
// carries NO LLVM auto-unique ".N" tail. A ".N" after the name is the
// COLLISION, visible in the object file (the issue's own `nm` output shows
// `vt$Box$spec0.3`).
bool isPlainSpecName(const std::string& name, const std::string& prefix) {
    if (name.size() <= prefix.size()) return false;
    if (name.compare(0, prefix.size(), prefix) != 0) return false;
    for (std::size_t i = prefix.size(); i < name.size(); ++i)
        if (name[i] < '0' || name[i] > '9') return false;
    return true;
}

// There is a symbol whose name is exactly `prefix` + digits — the family's
// name for THIS type, with no auto-unique tail.
bool hasPlainSpecName(const std::vector<NmSym>& syms, const std::string& prefix) {
    for (const NmSym& s : syms)
        if (isPlainSpecName(s.name, prefix)) return true;
    return false;
}

// The issue's own repro SHAPE: one module, two enclosing types, each with a
// nested GENERIC class of the SAME simple name, each holding an `owned T`
// field (the `owned T` field is what makes the specialized vtable + the
// specialized disposer exist at all).
//
// THE SPELLING IS §7.9-CURRENT, NOT THE ISSUE'S 2026-11 TEXT. The issue's
// literal repro spelled the constructor `constructor(f: T) f := f;` and
// instantiated the boxes at `int`; on r30-c1 the constructor spelling is
// refused (MEASURED on r30-c1, `scripts/agent_check.sh --probe`):
//   * `f := f` assigns the PARAMETER to itself and never the FIELD, so §7.9
//     rejects it — "constructor does not initialize non-nullable field `f`".
//     The repair spells it `constructor(owned f: T) this.f := f;`, which
//     assigns the field on the constructor's normal-exit path;
//   * the parameter must be `owned`, not a plain borrow: storing a borrow
//     into an `owned` field is refused ("a borrow cannot be stored into an
//     `owned` field", §28.3 / §28.5 / §28.8).
//
// The boxes are instantiated at a CLASS-typed argument (`Res`, a class with a
// destructor) rather than at `int`, which keeps the `owned` field a REFERENCE:
// under §28.1 the `owned` marker of a bare type parameter is erased at a
// primitive substitution, so at `int` the field lowers to a VALUE and the
// object's layout is {vtable, disposed, i32} — the same layout the OTHER
// module's `v: T` box has. At a class type the field lowers to a pointer
// ({vtable, disposed, ptr}), so the two same-named boxes really do have
// DIFFERENT layouts (MEASURED: `class.Box$spec0 = { ptr, i8, ptr }` against
// `class.Box$spec0.0 = { ptr, i8, i32 }`), which is what makes the
// cross-module row's wrong-layout read observable — and it gives the leak
// oracle a heap allocation to count.
//
// The SHAPE the rows depend on — two same-named nested generic classes in one
// module, each holding an `owned` field — is unchanged.
const char* kIssueRepro =
    "module M;\n"
    "class Res\n  destructor end destructor;\nend Res;\n"
    "class Outer1\n"
    "  public class Box<T>\n"
    "    public owned f: T;\n"
    "    public constructor(owned f: T) this.f := f; end constructor;\n"
    "  end Box;\n"
    "end Outer1;\n"
    "class Outer2\n"
    "  public class Box<T>\n"
    "    public owned f: T;\n"
    "    public constructor(owned f: T) this.f := f; end constructor;\n"
    "  end Box;\n"
    "end Outer2;\n"
    "class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Outer1.Box<Res>(new Res());\n"
    "    using var b := new Outer2.Box<Res>(new Res());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The issue's repro ACROSS MODULES — the form in which the collision is a
// memory-safety bug rather than a confusing symbol name. Two modules export a
// same-named GENERIC class with DIFFERENT layouts (`owned f: T` lowers to a
// pointer; a plain `v: T` lowers to the value), and the app derives from one
// of them.
//
// `LibA.Box<T>` has `public owned f: T;` — a REFERENCE field, so the layout
// is {vtable, disposed, ptr}. `LibB.Box<T>` has `public v: T;` — a VALUE
// field, so the layout is {vtable, disposed, i32} for `T = int`. The derived
// class's disposal runs the BASE's core disposer, so a base core that reads
// the wrong field reads past the end of the object.
//
// Each class carries the §7.9-conforming constructor the repair adds
// (`owned f: T` / `v: T` assigned to the field): without it §7.9 refuses the
// non-nullable field ("needs an initializer or a constructor that assigns it").
const char* kLibA =
    "module LibA;\n"
    "public class Res\n"
    "  destructor end destructor;\n"
    "end Res;\n"
    "public class Box<T>\n"
    "  public owned f: T;\n"
    "  public constructor(owned f: T) this.f := f; end constructor;\n"
    "end Box;\n";

const char* kLibB =
    "module LibB;\n"
    "public class Box<T>\n"
    "  public v: T;\n"
    "  public constructor(v: T) this.v := v; end constructor;\n"
    "end Box;\n";

const char* kCrossModuleApp =
    "module App3;\n"
    "import LibA;\n"
    "import LibB;\n"
    "class Derived : LibB.Box<int>\n"
    "  public constructor() base(5); end constructor;\n"
    "end Derived;\n"
    "class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new LibA.Box<LibA.Res>(new LibA.Res());\n"
    "    using var b := new LibB.Box<int>(3);\n"
    "    using var d := new Derived();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The whole diagnostics text of a run, for the sanitizer / leak oracles.
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const bezel::test::JitResult& r, int exitCode,
                 const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const bezel::test::JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the SPECIALIZED VTABLE family (`vt$<name>$specN`).
//
// RED on the base: the object file carries `vt$Box$spec0` and
// `vt$Box$spec0.3` — the bare simple-name spelling plus LLVM's auto-unique
// tail — and NOT the qualified spelling this row requires.
// GREEN with the fix: `vt$M.Outer1+Box.1$specN` and
// `vt$M.Outer2+Box.1$specN`, each with NO auto-unique tail.
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_vtable_disposer_mangled_10469,
           specialized_vtable_names_are_qualified_by_the_owning_type) {
    auto dir = wtScratchDir("wt-10469");
    std::string stem = unique_stem("bezel_10469_");
    TempFile src((dir / (stem + "_repro.bzl")).string());
    TempFile obj((dir / (stem + "_repro.o")).string());

    writeSource(src.path, kIssueRepro);
    BEZEL_EXPECT_TRUE(compileToObject(src.path, obj.path));

    std::vector<NmSym> syms = nmSymbols(obj.path);
    for (const std::string& n : namesWith(syms, "vt$"))
        std::cout << "    [ vtable symbol ] " << n << "\n";

    // Each type's specialized vtable carries ITS OWN qualified name.
    BEZEL_EXPECT_TRUE(hasPlainSpecName(syms, "vt$M.Outer1+Box.1$spec"));
    BEZEL_EXPECT_TRUE(hasPlainSpecName(syms, "vt$M.Outer2+Box.1$spec"));

    // The bare simple-name spelling is GONE — it is what collided.
    for (const std::string& n : namesWith(syms, "vt$"))
        BEZEL_EXPECT_TRUE(n.find("vt$Box$spec") == std::string::npos);
}

// ---------------------------------------------------------------------------
// ROW 2 — the SPECIALIZED DISPOSER family (`bz$<name>$Dispose$specN`,
// `bz$<name>$DisposeCore$specN`).
//
// RED on the base: `bz$Box$Dispose$spec0` / `bz$Box$Dispose$spec0.4` and
// `bz$Box$DisposeCore$spec0` / `bz$Box$DisposeCore$spec0.5` — the bare
// spelling plus the auto-unique tails.
// GREEN with the fix: each carries its own type's qualified name.
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_vtable_disposer_mangled_10469,
           specialized_disposer_names_are_qualified_by_the_owning_type) {
    auto dir = wtScratchDir("wt-10469");
    std::string stem = unique_stem("bezel_10469_");
    TempFile src((dir / (stem + "_repro.bzl")).string());
    TempFile obj((dir / (stem + "_repro.o")).string());

    writeSource(src.path, kIssueRepro);
    BEZEL_EXPECT_TRUE(compileToObject(src.path, obj.path));

    std::vector<NmSym> syms = nmSymbols(obj.path);
    for (const std::string& n : namesWith(syms, "bz$Box"))
        std::cout << "    [ disposer symbol ] " << n << "\n";

    BEZEL_EXPECT_TRUE(
        hasPlainSpecName(syms, "bz$M.Outer1+Box.1$Dispose$spec"));
    BEZEL_EXPECT_TRUE(
        hasPlainSpecName(syms, "bz$M.Outer2+Box.1$Dispose$spec"));
    BEZEL_EXPECT_TRUE(
        hasPlainSpecName(syms, "bz$M.Outer1+Box.1$DisposeCore$spec"));
    BEZEL_EXPECT_TRUE(
        hasPlainSpecName(syms, "bz$M.Outer2+Box.1$DisposeCore$spec"));

    // The bare simple-name spelling is GONE — it is what collided.
    for (const std::string& n : namesWith(syms, "bz$"))
        BEZEL_EXPECT_TRUE(n.find("bz$Box$Dispose") == std::string::npos);
}

// ---------------------------------------------------------------------------
// ROW 3 — the IMPORTED side: the private fallback descriptor (`td$<name>$specN`)
// and the imported generic's specialized vtable / core disposer.
//
// This is the half the issue's one-module measurement could not reach: the
// importer is where the NAME LOOKUP that binds a base's core disposer by name
// happens, so it is where the collision turns into a wrong-layout disposal.
//
// RED on the base: `vt$Box$specN`, `td$Box$specN` and
// `bz$Box$DisposeCore$specN` — the bare spelling.
// GREEN with the fix: the defining module's qualified name.
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_vtable_disposer_mangled_10469,
           imported_generic_specialized_names_carry_the_defining_module) {
    auto dir = wtScratchDir("wt-10469");
    std::string stem = unique_stem("bezel_10469_");
    TempFile libSrc((dir / (stem + "_libA.bzl")).string());
    TempFile libObj((dir / (stem + "_libA.o")).string());
    TempFile appSrc((dir / (stem + "_app.bzl")).string());
    TempFile appObj((dir / (stem + "_app.o")).string());

    writeSource(libSrc.path, kLibA);
    writeSource(appSrc.path,
        "module App;\n"
        "import LibA;\n"
        // `LibA.Box<Array<(T) -> T>>` — the type argument holds a FUNCTION
        // type, which is not reified (§12.7), so it is not a CONCRETE
        // argument (§31.4's identity needs a concrete argument). That is the
        // case in which the importer has no shared descriptor to borrow and
        // mints the PRIVATE FALLBACK descriptor (`td$<name>$specN`) instead —
        // the one member of the `td$` family this row can reach.
        //
        // fix #3524: the row used to reach that descriptor with
        // `LibA.Box<Array<T>>`, through the ERASED template of `Holder<T>`,
        // where `T` was an open argument. The erased template now reads its
        // own parameter as the placeholder `int` (§14.1), so that argument
        // is the concrete `Array<int>` there as it is in `Holder<int>`.
        "public class Holder<T>\n"
        "  public owned b: LibA.Box<Array<(T) -> T>>;\n"
        "  public constructor() this.b := new LibA.Box<Array<(T) -> T>>(new Array<(T) -> T>(2)); end constructor;\n"
        "end Holder;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    using var h := new Holder<int>();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");

    BEZEL_EXPECT_TRUE(compileToObject(libSrc.path, libObj.path));
    std::vector<bezel::Dependency> deps;
    deps.push_back(bezel::Dependency{libObj.path, libObj.path});
    BEZEL_EXPECT_TRUE(compileToObject(appSrc.path, appObj.path, deps));

    std::vector<NmSym> syms = nmSymbols(appObj.path);
    for (const std::string& n : namesWith(syms, "$spec"))
        std::cout << "    [ specialized symbol ] " << n << "\n";

    // The imported generic's specialized vtable, its private fallback
    // descriptor and its specialized core disposer all name the DEFINING
    // module's type.
    BEZEL_EXPECT_TRUE(hasPlainSpecName(syms, "vt$LibA.Box.1$spec"));
    BEZEL_EXPECT_TRUE(hasPlainSpecName(syms, "td$LibA.Box.1$spec"));
    BEZEL_EXPECT_TRUE(hasPlainSpecName(syms, "bz$LibA.Box.1$DisposeCore$spec"));
    // The bare simple-name spelling is GONE — it is what collided.
    for (const std::string& n : namesWith(syms, "$spec"))
        BEZEL_EXPECT_TRUE(n.find("vt$Box$spec") == std::string::npos);
    for (const std::string& n : namesWith(syms, "$spec"))
        BEZEL_EXPECT_TRUE(n.find("td$Box$spec") == std::string::npos);
    for (const std::string& n : namesWith(syms, "$spec"))
        BEZEL_EXPECT_TRUE(n.find("bz$Box$DisposeCore$spec") == std::string::npos);
}

// ---------------------------------------------------------------------------
// ROW 4 — THE ISSUE'S REPRO, SPELLED FOR §7.9 (see `kIssueRepro`'s note),
// BEHAVIOURALLY (defence in depth).
//
// The one-module form is behaviourally CLEAN on the base — which is exactly why
// the issue called the defect benign — so this row is GREEN on both sides.
// It is here to catch a regression a future rename could introduce.
//
// The loop runs the construction/disposal pair 200 times so the leak oracle
// has something to count, and the ASan leg covers the use-after-free shape.
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_vtable_disposer_mangled_10469,
           issue_repro_runs_clean_under_the_asan_leg) {
    std::string src =
        "module M;\n"
        "class Res\n  destructor end destructor;\nend Res;\n"
        "class Outer1\n"
        "  public class Box<T>\n"
        "    public owned f: T;\n"
        "    public constructor(owned f: T) this.f := f; end constructor;\n"
        "  end Box;\n"
        "end Outer1;\n"
        "class Outer2\n"
        "  public class Box<T>\n"
        "    public owned f: T;\n"
        "    public constructor(owned f: T) this.f := f; end constructor;\n"
        "  end Box;\n"
        "end Outer2;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var a := new Outer1.Box<Res>(new Res());\n"
        "      using var b := new Outer2.Box<Res>(new Res());\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";

    auto r = bezel::test::runAotChecked(src);
    didNotCrash(r, 0, "ok\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// ROW 5 — THE BEHAVIOURAL ORACLE, and the one that is RED on the base.
//
// The issue's repro across MODULES: two modules export a same-named GENERIC
// class with DIFFERENT layouts, and the app derives from one of them.
//
// On the base the importer's NAME LOOKUP
//
//     module_->getFunction("bz$" + ts->name + "$DisposeCore" + suffix)
//
// finds the FIRST module's core disposer for the SECOND module's type (LLVM
// auto-unique renamed the second to `bz$Box$DisposeCore$spec0.5`, so the
// lookup by the bare name lands on the first). `Derived : LibB.Box<int>`
// (layout {vtable, disposed, i32}) then runs `LibA.Box`'s core (layout
// {vtable, disposed, ptr}), which reads a pointer the object does not have:
// an AddressSanitizer heap-buffer-overflow.
//
// RED on the base (the ASan report), GREEN with the fix (exit 0, "ok").
//
// The program's SPELLING follows the §7.9 repair (`kLibA`/`kLibB` above):
// `Derived : LibB.Box<int>` chains to the base's §7.9-conforming constructor
// with `base(5)`, and the two boxes are built with their constructors'
// arguments (`new LibA.Box<LibA.Res>(new LibA.Res())`, `new LibB.Box<int>(3)`).
// The LAYOUT DIFFERENCE the row depends on is unchanged: `LibA.Box` holds a
// REFERENCE field (ptr) and `LibB.Box<int>` holds a VALUE field (i32).
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_vtable_disposer_mangled_10469,
           cross_module_same_named_generics_dispose_with_their_own_core) {
    std::vector<ModuleSource> mods;
    mods.push_back({"LibA", kLibA});
    mods.push_back({"LibB", kLibB});
    mods.push_back({"App3", kCrossModuleApp});

    bezel::codegen::CodegenOptions opts;
    opts.checkedContracts = true;
    opts.sanitizeAddress = true;
    auto r = runAotModules(mods, "App3", opts);

    const std::string text = diagnosticText(r);
    if (text.find("ERROR: AddressSanitizer") != std::string::npos)
        std::cout << "    [ ASAN ] " << text << "\n";
    didNotCrash(r, 0, "ok\n");
}
