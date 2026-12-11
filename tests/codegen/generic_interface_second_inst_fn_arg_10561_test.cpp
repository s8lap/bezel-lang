// Regression tests for #10561: a class that implements ONE generic interface
// at TWO instantiations, where the SECOND instantiation's type argument is a
// FUNCTION type, dispatched a call through the second instantiation to the
// FIRST instantiation's witness.
//
// Spec §11.1 / §11.2 (v0.361): a generic interface may be listed at two or
// more instantiations (`class Impl: IA<int>, IA<(string) -> int>`), and EACH
// obligation is met by its own witness overload — so a call through
// `IA<(string) -> int>` runs `Get(v: (string) -> int)` and a call through
// `IA<int>` runs `Get(v: int)`.
//
// Before the fix the per-instantiation ITAB mechanism (#5115) keyed each
// instantiation by that instantiation's RUNTIME TYPE DESCRIPTOR
// (`instanceDescriptorFor`), which the runtime-erasure rules make
// unavailable for a function-typed argument: `descTypeArgConcrete` refuses
// it (§12.7 — a function value carries no runtime type test) and
// `appendDescKey` collapses every function-typed argument onto the single
// key "F;". So the class emitted ONE itab (the shared one) and the call
// through the second instantiation ran the FIRST instantiation's witness —
// MEASURED by the issue: a garbage value (the closure pointer read as the
// `int` witness's argument), and a SEGV under ASan when BOTH
// instantiations were function-typed.
//
// The fix gives the per-instantiation itab mechanism its OWN key — a
// dedicated LinkOnceODR global per (interface, instantiation), named by a
// STRUCTURAL spelling of the arguments (a function type's parameters and
// return type included) — and reads the instantiations with the weaker
// ITAB-level concreteness predicate (a function type is a STATIC type, so it
// names an instantiation of its own). The runtime type-identity rules are
// untouched: no per-monomorphization descriptor is minted for a
// function-typed argument, and no `is`/`as` target may name one.
//
// per §11.1, §11.2, §12.7, v0.361, #10561, #5115

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The issue's literal repro: `class Impl: IA<int>, IA<(string) -> int>` —
// the SECOND instantiation's type argument is a FUNCTION type. The call
// through `IA<(string) -> int>` must run `Get(v: (string) -> int)`, which
// returns `v("abcd") + 1000` = 1004. Pre-fix it ran `Get(v: int)` and
// printed the closure pointer as an int (a garbage value).
const char* kImplDecl =
    "module P;\n"
    "public interface IA<T>  method Get(v: T): int;  end IA;\n"
    "public class Impl: IA<int>, IA<(string) -> int>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(v: int): int return v; end Get;\n"
    "  public method Get(v: (string) -> int): int "
    "return v(\"abcd\") + 1000; end Get;\n"
    "end Impl;\n"
    "public class Prog\n"
    "  public static method Main()\n";

// The 200× loop — the closure is created, called and released 200 times, so
// a wrong witness (the `int` one, which reads the closure as an `int`
// argument) or a missing release shows up under the sanitizer.
const char* kLoop200 =
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var a := new Impl();\n"
    "      var b: IA<(string) -> int> := a;\n"
    "      total := total + b.Get(lambda(s: string) => s.Length);\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Prog;\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
//
// §11.1 / §11.2 (v0.361): the call through the SECOND instantiation runs the
// SECOND instantiation's witness. The pre-fix program printed a garbage int
// (the closure pointer read as the `int` witness's argument); the expected
// value is 1004.
BEZEL_TEST(generic_interface_second_inst_fn_arg_10561,
           issue_repro_second_instantiation_runs_its_own_witness) {
    auto r = runAot(std::string(kImplDecl) +
        "    using var a := new Impl();\n"
        "    var b: IA<(string) -> int> := a;\n"
        "    Console.WriteLine(b.Get(lambda(s: string) => s.Length));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectClean(r, 0, "1004\n");
}

// The same dispatch, 200 times — the closure's lifetime is exercised under
// the sanitizer, and the accumulation pins the value 200 times over (a wrong
// witness would print a garbage total).
BEZEL_TEST(generic_interface_second_inst_fn_arg_10561,
           issue_repro_second_instantiation_200x_no_leak) {
    auto r = runAot(std::string(kImplDecl) + kLoop200);
    expectClean(r, 0, "200800\n");
    assertNoLeak(r);
}

// ── CONTROL: the FIRST instantiation is unchanged ─────────────────────────────
//
// `class Impl2: IA<(string) -> int>, IA<int>` — the function-typed
// instantiation comes FIRST, so the class's shared itab already held the
// right witness and the call was correct before the fix. It must stay
// correct (§11.1: each obligation is met by its own witness).
BEZEL_TEST(generic_interface_second_inst_fn_arg_10561,
           control_first_instantiation_fn_arg_unchanged) {
    auto r = runAot(
        "module P;\n"
        "public interface IA<T>  method Get(v: T): int;  end IA;\n"
        "public class Impl2: IA<(string) -> int>, IA<int>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(v: int): int return v; end Get;\n"
        "  public method Get(v: (string) -> int): int "
        "return v(\"abcd\") + 1000; end Get;\n"
        "end Impl2;\n"
        "public class Prog\n"
        "  public static method Main()\n"
        "    using var a := new Impl2();\n"
        "    var b: IA<(string) -> int> := a;\n"
        "    Console.WriteLine(b.Get(lambda(s: string) => s.Length));\n"
        "    var c: IA<int> := a;\n"
        "    Console.WriteLine(c.Get(7));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectClean(r, 0, "1004\n7\n");
}

// ── CONTROL: BOTH instantiations function-typed ──────────────────────────────
//
// `class Impl3: IA<(int) -> int>, IA<(string) -> int>` — the issue measured a
// SEGV here under ASan (the call through the second instantiation ran the
// first one's witness, which read the closure as an `int` argument). The two
// function types must be DISTINCT instantiations (§11.2), each with its own
// witness.
BEZEL_TEST(generic_interface_second_inst_fn_arg_10561,
           control_two_fn_typed_instantiations_are_distinct) {
    auto r = runAot(
        "module P;\n"
        "public interface IA<T>  method Get(v: T): int;  end IA;\n"
        "public class Impl3: IA<(int) -> int>, IA<(string) -> int>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(v: (int) -> int): int return v(1) + 100; end Get;\n"
        "  public method Get(v: (string) -> int): int "
        "return v(\"abcd\") + 1000; end Get;\n"
        "end Impl3;\n"
        "public class Prog\n"
        "  public static method Main()\n"
        "    using var a := new Impl3();\n"
        "    var b: IA<(string) -> int> := a;\n"
        "    Console.WriteLine(b.Get(lambda(s: string) => s.Length));\n"
        "    var c: IA<(int) -> int> := a;\n"
        "    Console.WriteLine(c.Get(lambda(x: int) => x + 1));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectClean(r, 0, "1004\n102\n");
}
