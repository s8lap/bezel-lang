// Regression test for issue #10172 (§14.2 / §11.8 / §22.6, v0.361).
//
// The CLASS-bound counterpart of #10134.  §14.2 admits a bound that names
// ANOTHER TYPE PARAMETER ("another type parameter — of the same
// declaration, or of the enclosing type"), and it is that parameter's own
// constraints that put its members on `T`'s surface.  So `where T: U` with
// `U: ShapeB` (a CLASS) is a bound CHAIN too, and `v.Area()` through a
// `T`-typed receiver is a call of `ShapeB.Area`.
//
// THE DEFECT.  Every generic declaration is also emitted once UNSPECIALISED
// (the erased template), with its type parameters erased to the `int` (i32)
// placeholder.  #6870 erases a DIRECT class bound to a POINTER, so the direct
// shape dispatches for real; the chain's `T` is still the i32 placeholder, so
// `v.Area()` reached issue #484's non-pointer-receiver guard in
// `emitMethodCall`, the call did not lower, and at a CALL-ARGUMENT position
// the compile STOPPED on
//
//     internal: lowerExpr returned null for call argument in
//     buildOrderedArgs — #1386
//
// — an internal ERROR refusing a legal program (Appendix C).  At an
// interpolation-hole position the same failure degraded to the #5032 warning;
// `runAot` cannot see a warning on a successful compile, so that half is
// pinned by the lit rows
// tests/lit/generic_tparam_class_bound_chain_member_no_degrade_10172.bzl and
// tests/lit/interp_t_member_dead_template_body_warns_5032.bzl.
//
// THE FIX (LlvmBackend_Calls2.cpp, the #10103/#10134 arm only) walks the
// bound chain to the CLASS bounds at its end as well, exactly as it walks to
// the INTERFACE bounds: the declaring class, or one of its ancestors, holds
// the member.  The root `Object` stays excluded (it is the one class that
// admits a primitive, so a template over it is LIVE at `int`).  The
// placeholder stays unobservable: a class bound admits class subtypes only
// (§14.2's `SomeClass` arm), so the chain's erased `T` — the i32
// placeholder, which no class value fits — has no reachable substitution; the
// SPECIALISED body runs and computes the real value, which every row asserts
// on stdout.
//
// Every row is RED on the base (r44-c60-10134): the compile stops on the
// #1386 error.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro, verbatim: an enclosing-type parameter `U: ShapeB` and a
// method parameter `T: U`, the bound call at a call-argument position.
const char* kIssueRepro =
    "module M;\n"
    "public class ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public virtual method Area(): int return 1; end Area;\n"
    "end ShapeB;\n"
    "public class SqN: ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public override method Area(): int return 7; end Area;\n"
    "end SqN;\n"
    "public static class GN<U> where U: ShapeB\n"
    "  public static method Take(n: int): int return n; end Take;\n"
    "  public static method Interp<T>(v: T): string where T: U\n"
    "    return Take(v.Area()).ToString();\n"
    "  end Interp;\n"
    "end GN;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(GN<SqN>.Interp(new SqN()));\n"
    "  end Main;\n"
    "end Program;\n";

// A TWO-LEVEL chain: the method's own `V: U` link plus the enclosing type's
// `U: ShapeB` link, so the erased template's `T` reaches the class through
// TWO type-parameter bounds.  The member is read at a call-argument position
// and the program is repeated 200×, so the dispatch runs hundreds of times
// under the sanitizer (a one-shot call can hide a wrong ABI).
const char* kTwoLevelChain =
    "module M;\n"
    "public class ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public virtual method Area(): int return 1; end Area;\n"
    "end ShapeB;\n"
    "public class SqN: ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public override method Area(): int return 7; end Area;\n"
    "end SqN;\n"
    "public static class GN<U> where U: ShapeB\n"
    "  public static method Take(n: int): int return n; end Take;\n"
    "  public static method Chain<V, T>(v: T): string where V: U where T: V\n"
    "    return Take(v.Area()).ToString();\n"
    "  end Chain;\n"
    "end GN;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    for var i in 0..<200 do\n"
    "      Console.WriteLine(GN<SqN>.Chain<SqN, SqN>(new SqN()));\n"
    "    end for;\n"
    "  end Main;\n"
    "end Program;\n";

// A THREE-LEVEL chain: `T: V`, `V: W`, `W: U`, `U: ShapeB` — three
// type-parameter bounds before the class.  The member is read at BOTH
// positions at once (the call-argument one and the interpolation-hole one),
// so the row covers the two sites the issue names.
const char* kThreeLevelChain =
    "module M;\n"
    "public class ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public virtual method Area(): int return 1; end Area;\n"
    "end ShapeB;\n"
    "public class SqN: ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public override method Area(): int return 7; end Area;\n"
    "end SqN;\n"
    "public static class GN<U> where U: ShapeB\n"
    "  public static method Take(n: int): int return n; end Take;\n"
    "  public static method Chain<W, V, T>(v: T): string\n"
    "    where W: U where V: W where T: V\n"
    "    return $\"{Take(v.Area())}:{v.Area()}\";\n"
    "  end Chain;\n"
    "end GN;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(GN<SqN>.Chain<SqN, SqN, SqN>(new SqN()));\n"
    "  end Main;\n"
    "end Program;\n";

// A chain whose END class is reached through a BASE CLASS: the bound is
// `ShapeB`, but `Area` is declared by `ShapeB`'s own base `ShapeBase` —
// §14.2: the bound's surface includes its ancestors' members.  The subclass
// `SqN` overrides it, so the value discriminates a real dispatch (7) from
// the erased template's placeholder (0).
//
// The member is read at BOTH positions the issue names — the call-argument
// one (`Take(v.Area())`) and the interpolation-hole one (`v.Area()`) — so
// the row is RED on the base (the call-argument position STOPS the compile
// on the #1386 error; the hole alone would only warn, which `runAot` cannot
// see).
const char* kChainThroughBaseClass =
    "module M;\n"
    "public class ShapeBase\n"
    "  public constructor() end constructor;\n"
    "  public virtual method Area(): int return 1; end Area;\n"
    "end ShapeBase;\n"
    "public class ShapeB: ShapeBase\n"
    "  public constructor() end constructor;\n"
    "end ShapeB;\n"
    "public class SqN: ShapeB\n"
    "  public constructor() end constructor;\n"
    "  public override method Area(): int return 7; end Area;\n"
    "end SqN;\n"
    "public static class GN<U> where U: ShapeB\n"
    "  public static method Take(n: int): int return n; end Take;\n"
    "  public static method Interp<T>(v: T): string where T: U\n"
    "    return $\"{Take(v.Area())}:{v.Area()}\";\n"
    "  end Interp;\n"
    "end GN;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(GN<SqN>.Interp(new SqN()));\n"
    "  end Main;\n"
    "end Program;\n";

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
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

}  // namespace

// ── The issue's own repro, VERBATIM.  On the base the compile STOPS on the
//    #1386 error ("lowerExpr returned null for call argument in
//    buildOrderedArgs"), so the program never runs; fixed, it prints the
//    SPECIALISED value "7" — the virtual dispatch to `SqN.Area`, not the
//    erased template's placeholder. ──────────────────────────────────────────
BEZEL_TEST(generic_tparam_class_bound_chain_member_erased_template_10172,
           issue_repro_compiles_and_prints_the_specialised_value) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, "7\n");
}

// ── A TWO-LEVEL chain, repeated 200× under the sanitizer (ASan + LSan), so
//    the dispatch — and the leak net around it — is exercised hundreds of
//    times rather than once. ────────────────────────────────────────────────
BEZEL_TEST(generic_tparam_class_bound_chain_member_erased_template_10172,
           two_level_class_chain_is_leak_free) {
    JitResult r = runAotChecked(kTwoLevelChain);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "7\n";
    didNotCrash(r, 0, expected);
    assertNoLeak(r);
}

// ── A THREE-LEVEL chain, with the member read at BOTH positions the issue
//    names (the call-argument one and the interpolation-hole one). ─────────
BEZEL_TEST(generic_tparam_class_bound_chain_member_erased_template_10172,
           three_level_class_chain_prints_the_specialised_value) {
    JitResult r = runAot(kThreeLevelChain);
    didNotCrash(r, 0, "7:7\n");
}

// ── A chain whose end class is reached through a BASE CLASS: the bound is
//    `ShapeB`, the member is declared by `ShapeB`'s base `ShapeBase`.  The
//    overriding subclass makes the oracle discriminate: "7:7" is the real
//    dispatch, "0:0" would be the erased template's placeholder. ───────────
BEZEL_TEST(generic_tparam_class_bound_chain_member_erased_template_10172,
           chain_through_a_base_class_prints_the_specialised_value) {
    JitResult r = runAot(kChainThroughBaseClass);
    didNotCrash(r, 0, "7:7\n");
}
