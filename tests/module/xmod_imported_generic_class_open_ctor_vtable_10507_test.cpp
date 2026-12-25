// An imported generic class CONSTRUCTED AT AN OPEN TYPE PARAMETER must still get
// its vtable — issue #10507.
//
// §2.8.2 clause 2 (v0.361): "Instantiate every public generic type and generic
// method at arbitrary module-external type arguments satisfying the declared
// constraints. An external instantiation behaves identically to a same-module
// instantiation of the same generic at the same arguments." §22.8 (v0.361) orders
// construction (step 0 stores the primary parameters, step 1 runs the base chain,
// step 2 runs the field initializers) and the vtable install (§12.1 dispatch)
// belongs to the constructed object; §28.4 (v0.361) then disposes it.
//
// THE DEFECT (MEASURED on the base `r30-c1`): a generic class in module `Mid`
// whose method body constructs an IMPORTED generic class at an OPEN type
// parameter — `new LibB.Box<T>(v)`, with `T` the enclosing class's own type
// parameter — produced an object with NO vtable word at all. The allocation and
// the constructor's field stores were emitted, but the vtable store was not, so
// the scope-end disposal of the `using var` read the calloc-zero vtable word and
// called through it: `mov (%rbx),%rax; call *0x10(%rax)` → SIGSEGV on address
// 0x10. The plain build exited 139; the ASan build reported
// "AddressSanitizer: SEGV on unknown address 0x000000000010".
//
// WHY the vtable was missing: `Emitter::emitInstanceInit`
// (src/codegen/LlvmBackend_Setup.cpp) installs the vtable of an IMPORTED generic
// class only when a type substitution is active
// (`!subst_.llvmTypes().empty()`), and `buildImportedGenericVtable` returns
// null without one. An OPEN type parameter installs no substitution (the `#732`
// all-unbound rule in `lowerNew`, src/codegen/LlvmBackend_Exprs2.cpp), so the
// imported-generic arm was skipped, `specializedVtableFor` found no vtable for
// another module's type, and the object was left with a NULL vtable. The
// SAME-MODULE twin of that body installs the class's own shared `vt$<T>`, which
// is why the single-module program ran.
//
// The consumer (`App`) reaches the exporter's placeholder-compiled template
// (`bz$Mid.G.1$SetV`): the importer does not reconstruct a generic class's
// method body whose text names another module's type (§14.1/#783 — the
// reconstruction's fresh context knows only the exporting module's own types),
// and the `#10498` width gate declines every type argument whose
// representation is not the i32 placeholder. So `int`/`char` reach the
// (broken) template and every other type argument is declined with a clean
// diagnostic — which is why the defect is a SILENT wrong-code SEGV rather than
// a rejection.
//
// THE SHAPE (the issue's literal repro, four modules):
//   LibA — a NON-generic `Box` (so two `Box` types are in scope),
//   LibB — a generic `Box<T>`,
//   Mid  — `G<T>`, whose methods construct `LibB.Box<T>` at the OPEN type
//          parameter `T` (and, in `Gen`, a `LibA.Box`),
//   App  — instantiates `Mid.G<int>` and calls both methods, 200×.
//
// AFTER the fix the program runs: 200 × (42 + 5) = 9400, exit 0, no leak.
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from the
// modules' own `import` declarations.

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

// A NON-generic `Box`, so the exporting module has TWO `Box` types in scope
// (the issue's repro shape) and the qualified name `LibB.Box` is the only
// thing that picks the generic one.
const char* kLibANonGeneric =
    "module LibA; "
    "public class Box "
    "  public _v: int; "
    "  public constructor(v: int) _v := v; end constructor; "
    "  public method Val(): int => _v; "
    "end Box; ";

// The generic `Box<T>`. Its constructor's body (both stores) is what the
// exporting module's generic body must run, and `Val` reads back the `int`
// field so the row observes that the constructor body RAN (42), not merely
// that the program survived.
const char* kLibBGeneric =
    "module LibB; "
    "public class Box<T> "
    "  public _v: T; "
    "  public _n: int; "
    "  public constructor(v: T) _v := v; _n := 42; end constructor; "
    "  public method Val(): int => _n; "
    "end Box; ";

// The exporting module: a generic class whose method bodies construct an
// IMPORTED generic class at the OPEN type parameter `T`. `Gen` also builds a
// non-generic imported `Box`, so the row covers both imported shapes.
const char* kMid =
    "module Mid; "
    "import LibA; "
    "import LibB; "
    "public class G<T> "
    "  public method SetV(v: T): int "
    "    using var z := new LibB.Box<T>(v); "
    "    return z.Val(); "
    "  end SetV; "
    "  public method Gen(v: T): int "
    "    using var z := new LibB.Box<T>(v); "
    "    using var w := new LibA.Box(5); "
    "    return w.Val(); "
    "  end Gen; "
    "end G; ";

// The consumer: it instantiates `Mid.G<int>` and calls both methods, 200× (the
// neighbouring rows' shape — a one-shot leak repro hides under the
// sanitizer's noise).
const char* kApp =
    "module App; "
    "import Mid; "
    "public class Program "
    "  private static method Step(i: int): int "
    "    using var g := new Mid.G<int>(); "
    "    return g.SetV(i) + g.Gen(i); "
    "  end Step; "
    "  public static method Main(): int "
    "    var n := 0; "
    "    for var i in 0..<200 do "
    "      n := n + Step(i); "
    "    end for; "
    "    Console.WriteLine(n.ToString()); "
    "    return n - 9400; "
    "  end Main; "
    "end Program; ";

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
// normally with the program's own exit code and the exact expected output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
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

// §2.8.2 clause 2 / §22.8 / §28.4: an imported generic class constructed at an
// OPEN type parameter carries its vtable, so the exporting module's
// placeholder-compiled method body — the one the consumer reaches — runs to
// completion instead of faulting through a NULL vtable word.
//
// BEFORE the fix: the program is compiled and then SIGSEGVs (exit -1 through
// the harness, 139 in a plain build). AFTER the fix: 200 × (42 + 5) = 9400,
// exit 0, and nothing leaks.
BEZEL_TEST(xmod_imported_generic_class_open_ctor_vtable_10507,
           imported_generic_class_at_open_type_param_has_a_vtable_spec_2_8_2) {
    JitResult r = runAotModules({ModuleSource{"LibA", kLibANonGeneric},
                                  ModuleSource{"LibB", kLibBGeneric},
                                  ModuleSource{"Mid", kMid},
                                  ModuleSource{"App", kApp}},
                                 "App");
    expectClean(r, 0, "9400\n");
}

}  // namespace bezel::module
