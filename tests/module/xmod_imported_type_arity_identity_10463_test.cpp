// The imported module interface keys its exported types by the qualified name
// WITHOUT the generic arity — issue #10463.
//
// §2.8.3 rule 3 (v0.361) identifies a type program-wide by "its declaring
// module name, its qualified type name (including any enclosing-type path,
// §11.6), and its generic arity", and §2.2 (v0.361) compares names "together
// with their generic arity" and lets "arity select among the types rule 1 of
// §2.7 finds for an identifier".
//
// The IMPORTER keyed the imported types by the qualified name ONLY. The
// metadata carries no arity of its own — `ModuleMetadataBuilder::convertType`
// writes `ref->declaration->qualifiedTypeName()` — so the importer resolved a
// cross-module reference by NAME, and two types of the same name at two
// arities collapsed onto one symbol.
//
// MEASURED on the base (`r30-c1`, `a3c7320be`): the dependency's own
// signature names a type that two imported modules export at TWO arities, and
// the consumer is REJECTED at compile time — the importer bound BOTH
// references to the SAME symbol, so the consumer's own source-level
// resolution of the same name (`LibA.Box`) disagreed with the import path's
// view of the dependency's signature:
//
//   App.bzl:9:24: the call to `TakeA`: argument 1 has a type that is not
//   implicitly convertible to the target type (§5.1)
//
// AFTER the fix: the imported types are keyed by (qualified name, arity), each
// reference reaches the export whose arity it fixes, and the program RUNS.
//
// ⚠ THE TWO ARITIES LIVE IN TWO MODULES. A module that declares BOTH `Box`
// and `Box<T>` is rejected on the base by §11.3's well-formedness rule
// ("a top-level type named `Box` is already declared in this module"),
// and the fix that makes that module legal is #9567's — a SEPARATE lane's
// work. The two-module shape is the same shape of the same defect: the
// import path's key has no arity component, so a name that two modules
// export at two arities is one key.
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from
// the modules' own `import` declarations.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The two arities of the same name, as SEPARATE modules (a module that
// declares both is #9567's business — see the header). Each carries an
// INSTANCE method, so no static initializer is involved (the #428 family:
// #803 / #2291 / #6927 — an imported GENERIC type's static initializer never
// runs across the boundary, so a row whose twins carry STATIC FIELDS would
// measure that separate defect instead of this one).
const char* kLibANonGeneric =
    "module LibA; "
    "public class Box "
    "  public method Val(): int "
    "    return 7; "
    "  end Val; "
    "end Box; ";

const char* kLibBGeneric =
    "module LibB; "
    "public class Box<T> "
    "  public constructor(v: T) "
    "  end constructor; "
    "  public method Val(): int "
    "    return 5; "
    "  end Val; "
    "end Box; ";

// The same generic export, under the module name the second row uses.
const char* kLibGeneric =
    "module Lib; "
    "public class Box<T> "
    "  public constructor(v: T) "
    "  end constructor; "
    "  public method Val(): int "
    "    return 5; "
    "  end Val; "
    "end Box; ";

// The dependency: its exported signatures name BOTH arities — one bare
// (`LibA.Box`, arity 0) and one instantiated (`LibB.Box<int>`, arity 1).
// The importer resolves both by the qualified name "Box", so without the
// arity in the key they collapse onto one symbol.
const char* kMid =
    "module Mid; "
    "import LibA; "
    "import LibB; "
    "public class P "
    "  public static method TakeA(b: LibA.Box): int "
    "    return b.Val(); "
    "  end TakeA; "
    "  public static method TakeB(b: LibB.Box<int>): int "
    "    return b.Val(); "
    "  end TakeB; "
    "end P; ";

// The consumer: it names the two types ITSELF (its own source-level
// resolution is exact) and calls the dependency's methods. The import path's
// view of the dependency's SIGNATURE is what has to agree with it.
const char* kApp =
    "module App; "
    "import Mid; "
    "import LibA; "
    "import LibB; "
    "public class Q "
    "  private static method Once(a: LibA.Box, b: LibB.Box<int>): int "
    "    return Mid.P.TakeA(a) + Mid.P.TakeB(b); "
    "  end Once; "
    "  public static method Main(): int "
    "    var n := 0; "
    "    for var i in 0..<200 do "
    "      n := n + Q.Once(new LibA.Box(), new LibB.Box<int>(0)); "
    "    end for; "
    "    Console.WriteLine(n.ToString()); "
    "    return n - 2400; "
    "  end Main; "
    "end Q; ";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// §2.8.3 rule 3 / §2.2: the imported types are keyed by (qualified name,
// arity), so a dependency's own signature that names a type two modules
// export at two arities binds EACH reference to the export whose arity it
// fixes — and the consumer's own resolution of the same names agrees with
// the import path's view.
//
// BEFORE the fix: the importer resolved both references by the qualified
// name alone, so both bound to the SAME symbol and the consumer was
// REJECTED at compile time ("argument 1 has a type that is not implicitly
// convertible to the target type (§5.1)"). AFTER the fix: the program runs,
// 200 × (7 + 5) = 2400, and exits 0.
BEZEL_TEST(xmod_imported_type_arity_identity_10463,
           imported_type_identity_is_qualified_name_and_arity_spec_2_2) {
    JitResult r = runAotModules({ModuleSource{"LibA", kLibANonGeneric},
                                  ModuleSource{"LibB", kLibBGeneric},
                                  ModuleSource{"Mid", kMid},
                                  ModuleSource{"App", kApp}},
                                 "App");
    expectClean(r, 0, std::string("2400\n"));
}

// A dependency that DECLARES a type of the same name beside the imported one
// it names: the dependency's own `Box` (arity 0) must not shadow the
// imported `Lib.Box<T>` (arity 1) that its signature names.
//
// The reference is MODULE-QUALIFIED (`Lib.Box<int>`) — §2.2's remedy for the
// collision, and §2.7 rule 1's shadowing rule does not apply to a qualified
// spelling (the qualification names the module) — and the importer resolves
// the reference by NAME ALONE, so the module's OWN `Box` (arity 0) answered
// for it.
//
// BEFORE the fix: the consumer's argument (`Lib.Box<int>`) did not match the
// parameter type the importer had bound (the dependency's own `Box`), and the
// consumer was REJECTED at compile time. AFTER the fix: the parameter binds to
// `Lib.Box<T>`, the program runs, and the value is the imported twin's own
// (5, not the local `Box`'s 7).
BEZEL_TEST(xmod_imported_type_arity_identity_10463,
           imported_type_identity_is_not_shadowed_by_a_local_twin_spec_2_2) {
    JitResult r = runAotModules(
        {ModuleSource{"Lib", kLibGeneric},
         ModuleSource{"Mid",
                      "module Mid; "
                      "import Lib; "
                      "public class Box "
                      "  public method Val(): int "
                      "    return 7; "
                      "  end Val; "
                      "end Box; "
                      "public class P "
                      "  public static method Take(b: Lib.Box<int>): int "
                      "    return b.Val(); "
                      "  end Take; "
                      "end P; "},
         ModuleSource{"App",
                      "module App; "
                      "import Mid; "
                      "import Lib; "
                      "public class Q "
                      "  public static method Main(): int "
                      "    var n := 0; "
                      "    for var i in 0..<200 do "
                      "      n := n + Mid.P.Take(new Lib.Box<int>(0)); "
                      "    end for; "
                      "    Console.WriteLine(n.ToString()); "
                      "    return n - 1000; "
                      "  end Main; "
                      "end Q; "}},
        "App");
    expectClean(r, 0, std::string("1000\n"));
}

}  // namespace bezel::module
