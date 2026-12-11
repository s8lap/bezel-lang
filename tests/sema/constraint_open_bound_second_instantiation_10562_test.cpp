// Regression tests for #10562: an OPEN §14.2 bound (`where E: IA<T>`, whose
// argument names another type parameter) is satisfied only at the class's
// FIRST instantiation of the bound's declaration, so a class that implements
// the interface at two arguments — listed in the "other" order — is REFUSED.
//
// Spec §14.2 (v0.361), *Interface conformance*: `where T: IFoo` admits
// exactly the substitutions for which T conforms to `IFoo`; at `T := int` the
// bound is `IA<int>`, and `Impl2` conforms to `IA<int>` (§11.1: it lists it
// and declares `Get(v: int)`). Section 11.1 lets a class list ONE generic
// interface at two or more instantiations, each met by its OWN witness
// (§11.2) — so the SECOND instantiation is a conforming obligation, not a
// cycle.
//
// Before the fix the §14.2 conformance walk was told that the DECLARED
// bound was OPEN, and an OPEN bound could only be satisfied at the FIRST
// instantiation of its declaration in the candidate's conformance chain (the
// #10112 narrowing). `D<int, Impl2>(a, 5)` over
// `class Impl2: IA<string>, IA<int>` was therefore REFUSED with "type
// argument `Impl2` does not satisfy the constraint `where E: IA<int>`
// (§14.2)" — although the monomorphized body knows `T := int`, so the bound
// THERE is the CONCRETE `IA<int>`, which the codegen dispatches correctly.
//
// The fix reads the bound's OPENNESS from the bound AS IT STANDS AT THE
// SITE — after the instantiation site's substitution — so a bound the site
// has made concrete is no longer OPEN, and the walk may satisfy it at any
// instantiation of its declaration. A bound the site leaves OPEN (its
// argument still names an enclosing type parameter) keeps the #10112
// narrowing.
//
// per §14.2, §11.1, §11.2, v0.361, #10562, #10112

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

// The issue's literal repro: `class Impl2: IA<string>, IA<int>` — the bound
// `where E: IA<T>` names the SECOND instantiation at `T := int`, so the call
// must run `Get(v: int)` (42), not the first instantiation's witness.
const char* kImplDecl =
    "module M;\n"
    "public interface IA<T>  method Get(v: T): int;  end IA;\n"
    "public class Impl2: IA<string>, IA<int>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(v: string): int return 7; end Get;\n"
    "  public method Get(v: int): int return 42; end Get;\n"
    "end Impl2;\n"
    "public class Prog\n"
    "  static method D<T, E>(e: E, t: T): int where E: IA<T>\n"
    "    return e.Get(t);\n"
    "  end D;\n"
    "  public static method Main()\n";

// The 200x loop — the bound's dispatch runs 200 times, so a wrong witness
// (the FIRST instantiation's — `Get(v: string)` with an int) or a missing
// release shows up under the sanitizer. The accumulation pins the value 200
// times over.
const char* kLoop200 =
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var a := new Impl2();\n"
    "      total := total + D<int, Impl2>(a, 5);\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Prog;\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
//
// §14.2 (v0.361): at `T := int` the bound is `IA<int>`, and `Impl2` conforms
// to `IA<int>` (§11.1: it lists it) with its own witness (§11.2:
// `Get(v: int)` → 42). The pre-fix program was REFUSED with "type argument
// `Impl2` does not satisfy the constraint `where E: IA<int>` (§14.2)".
BEZEL_TEST(constraint_open_bound_second_instantiation_10562,
           issue_repro_open_bound_second_instantiation_is_admitted) {
    auto r = runAot(std::string(kImplDecl) +
        "    using var a := new Impl2();\n"
        "    Console.WriteLine(D<int, Impl2>(a, 5));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectClean(r, 0, "42\n");
}

// ── THE SAME BOUND, THE INSTANTIATIONS IN THE OTHER ORDER ───────────────────
//
// `class Impl3: IA<int>, IA<string>` and the call at `T := string`: the
// bound names the SECOND instantiation again. Pre-fix: REFUSED; the call
// must run the string witness (7).
BEZEL_TEST(constraint_open_bound_second_instantiation_10562,
           issue_repro_open_bound_second_instantiation_reversed_order) {
    auto r = runAot(
        "module M;\n"
        "public interface IA<T>  method Get(v: T): int;  end IA;\n"
        "public class Impl3: IA<int>, IA<string>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(v: string): int return 7; end Get;\n"
        "  public method Get(v: int): int return 42; end Get;\n"
        "end Impl3;\n"
        "public class Prog\n"
        "  static method D<T, E>(e: E, t: T): int where E: IA<T>\n"
        "    return e.Get(t);\n"
        "  end D;\n"
        "  public static method Main()\n"
        "    using var a := new Impl3();\n"
        "    Console.WriteLine(D<string, Impl3>(a, \"abcd\"));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectClean(r, 0, "7\n");
}

// ── THE SAME BOUND AT THE TYPE-NAMING SITE ──────────────────────────────────
//
// The other §14.2 site: the bound is checked when the CLASS is named, not
// when the method is called. `class Holder<K, E> where E: IA<K>` at
// `Holder<int, Impl2>` — the bound is `IA<K>`, and at `K := int` it is
// `IA<int>`, which `Impl2` conforms to. Pre-fix: REFUSED at the type-naming
// site with the same §14.2 message.
BEZEL_TEST(constraint_open_bound_second_instantiation_10562,
           issue_repro_open_bound_at_the_type_naming_site) {
    auto r = runAot(
        "module M;\n"
        "public interface IA<T>  method Get(v: T): int;  end IA;\n"
        "public class Impl2: IA<string>, IA<int>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(v: string): int return 7; end Get;\n"
        "  public method Get(v: int): int return 42; end Get;\n"
        "end Impl2;\n"
        "public class Holder<K, E> where E: IA<K>\n"
        "  public V: E;\n"
        "  public constructor(v: E) V := v; end constructor;\n"
        "end Holder;\n"
        "public class Prog\n"
        "  public static method Main()\n"
        "    using var a := new Impl2();\n"
        "    using var h := new Holder<int, Impl2>(a);\n"
        "    Console.WriteLine(h.V.Get(5));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectClean(r, 0, "42\n");
}

// ── THE SAME DISPATCH, 200x ─────────────────────────────────────────────────
//
// The bound's dispatch runs 200 times, so a wrong witness (the FIRST
// instantiation's — `Get(v: string)` with an int) or a missing release shows
// up under the sanitizer. The accumulation pins the value 200 times over.
BEZEL_TEST(constraint_open_bound_second_instantiation_10562,
           issue_repro_open_bound_second_instantiation_200x_no_leak) {
    auto r = runAot(std::string(kImplDecl) + kLoop200);
    expectClean(r, 0, "8400\n");
    assertNoLeak(r);
}
