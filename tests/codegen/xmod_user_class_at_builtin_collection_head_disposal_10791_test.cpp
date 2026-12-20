// fix #10791 — a USER CLASS that conforms to a BUILT-IN COLLECTION HEAD
// (`IList<T>` / `ICollection<T>` / `IEnumerable<T>`), declared in ONE module and
// bound in ANOTHER, is disposed by its own destructor — the cross-module twin
// of the one-module behaviour.
//
// ── SPEC (v0.363) ──────────────────────────────────────────────────────────
//
//   * §26.5 *Resolution* rule 2 (the no-member outcome): "An owned value held
//     at such a type is disposed by the language's discharge points alone —
//     scope end (§28.3), `using var` (§28.10), the discard `_ := x;`
//     (§17.13) — which dispatch to the runtime type's `Dispose()` … and
//     dispose nothing for a runtime-managed value."
//   * stdlib §4.1 (the borrowing collection interfaces): "None of the four
//     interfaces extends `IDisposable` … an owned value held at such a type is
//     disposed at its discharge points — scope end, `using var`, the discard
//     `_ := il;` — by dispatching to the runtime type (spec §17.13)."; and
//     stdlib §4.12 for `IEnumerable<T>`: "an owned `IEnumerable<T>` local … is
//     disposed at scope end, by `using var` or by the discard".
//   * §28.2 *The `IDisposable` contract*: "Every class instance is reclaimed by
//     compiler-inserted code at its holder's release point — scope end for a
//     local, a `using var` or an `owned` parameter (§28.3)".
//   * §2.8.3 rule 4 *Identity is one type at runtime, too*: the class is ONE
//     type in the running process, so the importer's copy of it is the same
//     type the exporter declared — the discharge point must reach the same
//     destructor whichever artifact produced the value.
//
// ── THE DEFECT ────────────────────────────────────────────────────────────
//
// The importer lowers the discharge of a slot whose STATIC type is a built-in
// collection head to the built-in collection's release — `bz_array_free_dynamic`
// for the array-backed heads — unless it can see that the slot actually holds
// a RAW USER-CLASS INSTANCE. `Emitter::rawUserClassInBuiltinInterfaceSlot`
// (src/codegen/LlvmBackend_Setup.cpp) is that test, and it asked for an
// `ast::TypeDecl` behind the initializer's type symbol. An IMPORTED class has
// NO `ast::TypeDecl` (the module loader keeps that gap deliberately
// load-bearing), so the test DECLINED for `new Lib.MyE()` and the importer
// released a class instance as if it were a `bz_array_t`.
//
// MEASURED on the base (r30-c1), the issue's literal repro — two REAL modules
// (`bezelc -c A` + `bezelc --import A.o B`), module A declaring
// `class MyE: IList<int>` and module B binding it:
//
//   * non-ASan: the run ABORTS — `free(): invalid pointer`, exit 134. gdb:
//     `#6 bz_array_free ()` ← `#7 main ()`; the generated code calls
//     `bz_array_free_dynamic` on the class instance, so the release reads a
//     `bz_array_t` header out of a class object and frees a pointer that is
//     not a chunk.
//   * ASan: the run does not abort, but the destructor NEVER ran (Live 200 /
//     Dtors 0) and LSan reported "Direct leak of 200 byte(s) in 50 object(s)"
//     — the class's owned `Array<int>` field.
//
// The ONE-MODULE twin of the same program disposes correctly (Live 0 / Dtors
// 200), and so does the cross-module PLAIN-class control (no built-in head):
// the gap is the built-in head plus the module boundary.
//
// ── THE FIX ───────────────────────────────────────────────────────────────
//
// `rawUserClassInBuiltinInterfaceSlot` now reads "is this a USER class?" as
// `sema::isUserDeclaredTypeSym` — a real `ast::TypeDecl` in-module, OR a
// populated `moduleName` when imported — which is the split
// `Emitter::builtinTypeName` (#2997) already uses to tell an imported user
// class from a reserved built-in. The imported class then takes the class
// disposal (`d.dynamicDispose` → the object's own vtable slot 2 = its
// `Dispose()`), exactly as the one-module shape does.
//
// ── ORACLE ────────────────────────────────────────────────────────────────
//
// `runAotModulesChecked` (#6379): the multi-module AOT path with generated-code
// ASan and LeakSanitizer (`detect_leaks=1:exitcode=99:abort_on_error=0`), so
// the abort, the missing destructor and the leak are all visible. Every row
// loops 200 times (the §17.13/§28.3 discharge point runs per iteration, and
// the leak is only LSan-visible when it is amplified).
//
// ── ROWS ──────────────────────────────────────────────────────────────────
//
// Every row is RED on the base (r30-c1) and GREEN with the fix:
//
//   R1 `IList<int>` head, `using var` — the issue's literal repro. Base:
//      abort `free(): invalid pointer` (exit 134).
//   R2 `ICollection<int>` head, `using var` — base: exit 0 but Live 200 /
//      Dtors 0 (the destructor never ran) and the owned field leaked.
//   R3 `IEnumerable<int>` head, `using var` — base: SEGV (exit 139).
//   R4 `IList<int>` head, the SCOPE-END discharge point (a plain `var`, no
//      `using`) — base: abort `free(): invalid pointer` (exit 134).
//   R5 `IReadOnlyList<int>` head, `using var` — the fourth borrowing head of
//      stdlib §4.1, the same array-backed shape as `IList<T>` — base: abort
//      `free(): invalid pointer` (exit 134).
//
// The spec-decided CONTROLS (green on the base — the one-module twin of R1 and
// the cross-module plain-class twin) are NOT rows: they are left with the
// lane's probes under `corpus-candidates/`, where the harvest lane turns them
// into conformance cases.
//
// ── NOT COVERED HERE ──────────────────────────────────────────────────────
//
// The EXPLICIT `e.Dispose()` spelling at a built-in head is a SEPARATE defect
// (it must be a compile error at all — §26.5's no-member outcome and stdlib
// §4.1 — and today it is neither); it is equally broken in ONE module, so it
// is not this issue's cross-module gap. Reported with the lane's handback.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText10791(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor LeakSanitizer reported anything.
void ranCleanly10791(const JitResult& r, const std::string& out) {
    if (!r.ran || r.stdoutText != out)
        std::cout << "    [ DIAG ] " << diagnosticText10791(r)
                  << "    [ STDOUT ] " << r.stdoutText << " [ RC ] "
                  << r.exitCode << "\n";
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10791(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("runtime error") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak10791(const JitResult& r) {
    const std::string text = diagnosticText10791(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
}

// The LIBRARY module: a user class conforming to the given built-in head,
// with a static live/destructor counter and an OWNED field (so a missing
// destructor is visible as a leak, not only as a counter).
std::string lib10791(const std::string& head, const std::string& members) {
    return "module Lib;\n"
           "public class MyE: " + head + "\n"
           "  public static Live: int := 0;\n"
           "  public static Dtors: int := 0;\n"
           "  private owned _a: Array<int>;\n"
           "  public constructor()\n"
           "    _a := new Array<int>(1);\n"
           "    MyE.Live := MyE.Live + 1;\n"
           "  end constructor;\n"
           "  destructor\n"
           "    MyE.Live := MyE.Live - 1;\n"
           "    MyE.Dtors := MyE.Dtors + 1;\n"
           "  end destructor;\n" +
           members +
           "end MyE;\n";
}

// The APP module: binds the imported class 200 times at the built-in head's
// type. `using` selects the `using var` discharge point; `scope` selects the
// scope-end one (§28.3) — a plain `var` with no `using`.
std::string app10791(const std::string& head, const std::string& spelling) {
    const std::string bind =
        spelling == "using" ? "using var e: " + head +
                                 " := new Lib.MyE();\n"
                           : "var e: " + head + " := new Lib.MyE();\n";
    return "module App;\n"
           "import Lib;\n"
           "public class Prog\n"
           "  public static method Main(): int\n"
           "    for var i in 0 ..< 200 do\n"
           "      " + bind +
           "    end for;\n"
           "    Console.WriteLine(Lib.MyE.Live);\n"
           "    Console.WriteLine(Lib.MyE.Dtors);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Prog;\n";
}

// The member set §12.5 requires of a conforming class at each head
// (stdlib §4.1 / §4.12).
const char* kMembersIList10791 =
    "  public pure property Count: int => _a.Count;\n"
    "  public property IsReadOnly: bool => false;\n"
    "  public property [i: int]: int get => _a[i]; set => _a[i] := value; end;\n"
    "  public method Add(item: int) _a.Add(item); end Add;\n"
    "  public method Clear() _a.Clear(); end Clear;\n"
    "  public method Contains(item: int): bool return _a.Contains(item); end Contains;\n"
    "  public method Remove(item: int): bool return _a.Remove(item); end Remove;\n"
    "  public method Insert(index: int, item: int) _a.Insert(index, item); end Insert;\n"
    "  public method GetEnumerator(): IEnumerator<int> return _a.GetEnumerator(); end GetEnumerator;\n";

const char* kMembersICollection10791 =
    "  public pure property Count: int => _a.Count;\n"
    "  public property IsReadOnly: bool => false;\n"
    "  public method Add(item: int) _a.Add(item); end Add;\n"
    "  public method Clear() _a.Clear(); end Clear;\n"
    "  public method Contains(item: int): bool return _a.Contains(item); end Contains;\n"
    "  public method Remove(item: int): bool return _a.Remove(item); end Remove;\n"
    "  public method GetEnumerator(): IEnumerator<int> return _a.GetEnumerator(); end GetEnumerator;\n";

const char* kMembersIEnumerable10791 =
    "  public method GetEnumerator(): IEnumerator<int> return _a.GetEnumerator(); end GetEnumerator;\n";

const char* kMembersIReadOnlyList10791 =
    "  public pure property Count: int => _a.Count;\n"
    "  public property [i: int]: int => _a[i];\n"
    "  public method GetEnumerator(): IEnumerator<int> return _a.GetEnumerator(); end GetEnumerator;\n";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — the issue's literal repro: `class MyE: IList<int>` declared in module
// Lib, bound at an `IList<int>`-typed `using var` in module App, 200 times.
// RED on the base: the run ABORTED — `free(): invalid pointer`, exit 134
// (the importer released the class instance through `bz_array_free_dynamic`).
// GREEN with the fix: every instance is disposed by its own destructor, so
// Live is 0 and Dtors is 200, and the owned field is released with it.
// §26.5 (the discharge points dispatch to the runtime type), §28.2, §28.10,
// stdlib §4.1, §2.8.3 rule 4, v0.363.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_user_class_at_builtin_collection_head_disposal_10791,
           issue_10791_literal_repro_ilist_using_var_spec_28_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", lib10791("IList<int>", kMembersIList10791)});
    mods.push_back({"App", app10791("IList<int>", "using")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranCleanly10791(r, "0\n200\n");
    assertNoLeak10791(r);
}

// ---------------------------------------------------------------------------
// R2 — the `ICollection<T>` head. RED on the base: exit 0, but Live 200 /
// Dtors 0 — the destructor never ran and the class's owned `Array<int>` field
// leaked (LSan: 200 byte(s) in 200 allocation(s)).
// §26.5, §28.2, stdlib §4.1, §2.8.3 rule 4, v0.363.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_user_class_at_builtin_collection_head_disposal_10791,
           issue_10791_icolllection_head_using_var_spec_28_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", lib10791("ICollection<int>", kMembersICollection10791)});
    mods.push_back({"App", app10791("ICollection<int>", "using")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranCleanly10791(r, "0\n200\n");
    assertNoLeak10791(r);
}

// ---------------------------------------------------------------------------
// R3 — the `IEnumerable<T>` head. RED on the base: SEGV, exit 139 (the
// importer took the iterator-format slot-1 dispatch, which for a class object
// is the class's `itmap$` global — the #2975 family).
// §26.5, §28.2, stdlib §4.12, §2.8.3 rule 4, v0.363.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_user_class_at_builtin_collection_head_disposal_10791,
           issue_10791_ienumerable_head_using_var_spec_28_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", lib10791("IEnumerable<int>", kMembersIEnumerable10791)});
    mods.push_back({"App", app10791("IEnumerable<int>", "using")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranCleanly10791(r, "0\n200\n");
    assertNoLeak10791(r);
}

// ---------------------------------------------------------------------------
// R4 — the SCOPE-END discharge point (§28.3) over the `IList<int>` head: a
// plain `var` with no `using`, so the slot is discharged when the enclosing
// block ends. RED on the base: `free(): invalid pointer`, exit 134 — the same
// release-the-class-instance-as-an-array path as R1, reached through the
// other discharge point.
// §26.5, §28.2, §28.3, stdlib §4.1, §2.8.3 rule 4, v0.363.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_user_class_at_builtin_collection_head_disposal_10791,
           issue_10791_ilist_scope_end_discharge_spec_28_3) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", lib10791("IList<int>", kMembersIList10791)});
    mods.push_back({"App", app10791("IList<int>", "scope")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranCleanly10791(r, "0\n200\n");
    assertNoLeak10791(r);
}

// ---------------------------------------------------------------------------
// R5 — the fourth borrowing head, `IReadOnlyList<T>` (stdlib §4.1): the same
// array-backed shape as `IList<T>`, so the base released the class instance
// through the array free. RED on the base: `free(): invalid pointer`,
// exit 134.
// §26.5, §28.2, stdlib §4.1, §2.8.3 rule 4, v0.363.
// ---------------------------------------------------------------------------
BEZEL_TEST(xmod_user_class_at_builtin_collection_head_disposal_10791,
           issue_10791_ireadonlylist_head_using_var_spec_28_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", lib10791("IReadOnlyList<int>", kMembersIReadOnlyList10791)});
    mods.push_back({"App", app10791("IReadOnlyList<int>", "using")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranCleanly10791(r, "0\n200\n");
    assertNoLeak10791(r);
}
