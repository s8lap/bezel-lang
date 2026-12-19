// Regression test for issue #10811 — a cross-module GENERIC virtual dispatch
// ran the BASE body instead of the imported generic class's override.
//
// THE RULE. §12.1 (v0.363): a call on a base-typed receiver dispatches to the
// MOST-DERIVED override of the member — "the override runs". §2.8.3 rule 4
// (v0.363): "an external instantiation behaves identically to a same-module
// instantiation of the same generic at the same arguments" — so the same
// program, split across two artifacts, must print the same thing.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ df353a873, two REAL modules —
// `bezelc -c` library object + `bezelc --import` app). The library declares a
// GENERIC base `VB<T>` with a virtual member and a derived `E<U>: VB<R>` that
// OVERRIDES it; the importer calls the member through `VB<R>`:
//
//   module VB10811Lib;
//   public record R(N: int);
//   public class VB<T>
//     public constructor() end constructor;
//     public virtual method M(x: T): string => "BASEBODY";
//   end VB;
//   public class E<U>: VB<R>
//     public constructor() end constructor;
//     public override method M(x: R): string => "d" + x.N.ToString();
//   end E;
//   public class Factory10811
//     public static method Make(): owned VB<R> return new E<int>(); end Make;
//   end Factory10811;
//
//   module VB10811App; import VB10811Lib;
//   public class Program10811
//     public static method Main(): int
//       var r1 := new R(1);
//       var r2 := new R(2);
//       var b: VB<R> := Factory10811.Make();
//       Console.WriteLine(b.M(r1));
//       Console.WriteLine(b.M(r2));
//       return 0;
//     end Main;
//   end Program10811;
//
//   one module   : d1 / d2         <- the OVERRIDE
//   two modules  : BASEBODY / BASEBODY   <- the BASE body (the defect)
//
// WHY. The SLOT TABLE is right on both sides: `Emitter::buildVtable` gives the
// imported generic base's `M` slot 6 and the imported `E<U>`'s override the
// SAME slot 6 (the #6075 re-keying aliases the base's `M#1#T.` key to the
// override's `M#1#Lib.R.`), in the exporter AND in the importer. The wrong
// value comes from the DISPATCH: `Emitter::emitVirtualGenericDispatch`
// (src/codegen/LlvmBackend_Calls2.cpp) scans the classes that could be the
// receiver's dynamic type and SKIPS a candidate that carries no descriptor in
// this module:
//
//     if (!descArray_.count(c)) continue;
//
// An IMPORTED **GENERIC** class has none: the exporter keeps a generic class's
// descriptor module-local (its PER-INSTANTIATION one, #1843), so the importer
// cannot name it and cannot tell whether the receiver is an instance of it.
// With the candidate skipped, the dispatch degenerates to its DEFAULT — the
// declaring class's own body — and calls the base's importer-side
// monomorphization (`VB$M$spec$R`) DIRECTLY: the base's body. An imported
// NON-generic class HAS a published descriptor (`td$<Type>`, §2.8.3 rule 4),
// so it reaches the branch and is matched by its descriptor — which is why the
// non-generic twin of this very shape dispatches correctly.
//
// The LOCAL twin of the same shape does not degenerate: the candidate's
// unbound type parameter makes the scan set #5247's `unboundNeedsGuard`, and
// the dispatch DECLINES (`return nullptr`) — the caller then dispatches
// through the object's VTABLE SLOT, which holds the defining module's own
// most-derived implementation. The imported case never reached that decline,
// because the candidate was skipped before the guard was set.
//
// THE FIX makes the skipped-candidate path DECLINE the dispatch the same way
// the local twin does, so the call falls through to the vtable-slot dispatch
// (§12.1). A WIDENED override (§12.1's `T` -> `T?`) keeps the pre-existing
// shape: the slot holds the family's UNIFORM (wide) ABI, which this module
// cannot reproduce at the call site (the exporter publishes the vtable, not
// the family's ABI — #10816), so declining there would turn today's wrong
// value into a mis-ABI call.
//
// THE ORACLE. `runAotModules` — a real `-c` library object and an `--import`
// app, compiled, linked and run; the rows assert the EXACT stdout and the
// exit code. The leak row uses `runAotModulesChecked` (ASan/LSan) over 201
// iterations, so a dispatch that also leaked could not hide. The record
// carries an `int` and not a `string` on purpose: a record with a string
// field passed through a virtual call leaks that string in the ONE-module
// program too (a PRE-EXISTING, unrelated defect — reported with this
// lane's handback), and a leak row must not stand on a leak that is not the
// row's subject.
//
// EVERY ROW IS RED WITHOUT THE FIX. The pre-fix values are named row by row
// below. The one-module twins are NOT gtest rows (lane contract §7: a row
// that is green on the base pins nothing): they travel as
// conformance-corpus candidates in
// `/var/tmp/bezel-scratch/r47-m127-10811/probes/corpus-candidates/`.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotModules / runAotModulesChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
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

// The library module: the generic base `VB<T>`, the record it is
// instantiated with, the derived class `E<U>` that overrides its virtual
// member, and the factory that mints one.
const char* kLib10811 =
    "module VB10811Lib;\n"
    "public record R(N: int);\n"
    "public class VB<T>\n"
    "  public constructor() end constructor;\n"
    "  public virtual method M(x: T): string => \"BASEBODY\";\n"
    "end VB;\n"
    "public class E<U>: VB<R>\n"
    "  public constructor() end constructor;\n"
    "  public override method M(x: R): string => \"d\" + x.N.ToString();\n"
    "end E;\n"
    "public class Factory10811\n"
    "  public static method Make(): owned VB<R>\n"
    "    return new E<int>();\n"
    "  end Make;\n"
    "end Factory10811;\n";

}  // namespace

// ROW 1 — the issue's literal shape: the generic base and its override are
// BOTH in the exporting module, and the importer calls the member through the
// generic base type `VB<R>`. §12.1: the most-derived override runs.
//
// RED without the fix: the importer ran the BASE body — the output was
// "BASEBODY\nBASEBODY\n" where the override's is "d1\nd2\n" (the one-module
// twin prints the latter).
BEZEL_TEST(xmod_generic_virtual_dispatch_10811,
           imported_generic_base_override_runs_the_override_12_1) {
    std::vector<ModuleSource> mods;
    mods.push_back({"VB10811Lib", kLib10811});
    mods.push_back({"VB10811App",
                    "module VB10811App;\n"
                    "import System;\n"
                    "import VB10811Lib;\n"
                    "public class Program10811\n"
                    "  public static method Main(): int\n"
                    "    var r1 := new R(1);\n"
                    "    var r2 := new R(2);\n"
                    "    var b: VB<R> := Factory10811.Make();\n"
                    "    Console.WriteLine(b.M(r1));\n"
                    "    Console.WriteLine(b.M(r2));\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program10811;\n"});
    JitResult r = bezel::test::runAotModules(mods, "VB10811App");
    ranWith(r, "d1\nd2\n");
}

// ROW 2 — the same family split over THREE modules: the generic base and the
// record live in `VB10811Lib`, the derived class with the override lives in a
// MIDDLE module that imports it, and the importer calls through `VB<R>`.
// §2.8.3 rule 4: the program's answer does not depend on which artifact
// produced the value.
//
// RED without the fix: the base body again ("BASEBODY\nBASEBODY\n").
BEZEL_TEST(xmod_generic_virtual_dispatch_10811,
           imported_generic_base_override_in_a_three_module_chain_12_1) {
    std::vector<ModuleSource> mods;
    mods.push_back({"VB10811Lib",
                    "module VB10811Lib;\n"
                    "public record R(N: int);\n"
                    "public class VB<T>\n"
                    "  public constructor() end constructor;\n"
                    "  public virtual method M(x: T): string => \"BASEBODY\";\n"
                    "end VB;\n"});
    mods.push_back({"VB10811Mid",
                    "module VB10811Mid;\n"
                    "import VB10811Lib;\n"
                    "public class E<U>: VB<R>\n"
                    "  public constructor() end constructor;\n"
                    "  public override method M(x: R): string => \"d\" + x.N.ToString();\n"
                    "end E;\n"
                    "public class Factory10811\n"
                    "  public static method Make(): owned VB<R>\n"
                    "    return new E<int>();\n"
                    "  end Make;\n"
                    "end Factory10811;\n"});
    mods.push_back({"VB10811App",
                    "module VB10811App;\n"
                    "import System;\n"
                    "import VB10811Lib;\n"
                    "import VB10811Mid;\n"
                    "public class Program10811\n"
                    "  public static method Main(): int\n"
                    "    var r1 := new R(1);\n"
                    "    var r2 := new R(2);\n"
                    "    var b: VB<R> := Factory10811.Make();\n"
                    "    Console.WriteLine(b.M(r1));\n"
                    "    Console.WriteLine(b.M(r2));\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program10811;\n"});
    JitResult r = bezel::test::runAotModules(mods, "VB10811App");
    ranWith(r, "d1\nd2\n");
}

// ROW 3 — the same dispatch 201 times, under the checked oracle (ASan/LSan):
// a wrong body that also leaked could not hide, and the row's own leak
// oracle is real (the program allocates a record per iteration and the
// override's result string is released by `Console.WriteLine`).
//
// RED without the fix: the base body ran, so the total was 0 ("total=0\n"
// where the override's is "total=694\n" — 201 iterations whose result is "d"
// followed by the index, i.e. 2 + 3 + 4 characters).
BEZEL_TEST(xmod_generic_virtual_dispatch_10811,
           imported_generic_base_override_loop_201_has_no_leak_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"VB10811Lib", kLib10811});
    mods.push_back({"VB10811App",
                    "module VB10811App;\n"
                    "import System;\n"
                    "import VB10811Lib;\n"
                    "public class Program10811\n"
                    "  public static method Main(): int\n"
                    "    var b: VB<R> := Factory10811.Make();\n"
                    "    var total := 0;\n"
                    "    for var i in 0..200 do\n"
                    "      var r := new R(i);\n"
                    "      total := total + b.M(r).Length;\n"
                    "    end for;\n"
                    "    Console.WriteLine(\"total=\" + total.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program10811;\n"});
    JitResult r =
        bezel::test::runAotModulesChecked(std::move(mods), "VB10811App");
    ranWith(r, "total=694\n");
    assertNoLeak(r);
}
