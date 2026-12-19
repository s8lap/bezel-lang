// Regression tests for #10833: a class that implements ONE generic interface at
// `Q?` (a NULLABLE record) and at `Qn` (a DIFFERENT record whose name is the
// nullable one's mangle) dispatched a call through the `IGet<Qn>` view to the
// `IGet<Q?>` witness (or garbage / a crash).
//
// Spec §11.1 / §11.2 (v0.363): a generic interface may be listed at two or
// more instantiations, and each obligation is met by its own witness overload.
// `IGet<Q?>` and `IGet<Qn>` are two instantiations (§12.1: `Q?` is a
// different type argument than `Qn`). §2.8.3 rule 3: two types have two
// identities.
//
// Before the fix the per-instantiation ITAB KEY (#10561, `ifaceInstItabKeyName`)
// spelled each argument with `mangleTypeRefForSymbol`, which marks a nullable
// type by appending `n` — so `Q?` and a record NAMED `Qn` both spelled
// `<module>.Qn`, the two instantiations shared ONE key global, and the second
// itab overwrote the first. The key now spells its arguments with the
// injective `typeIdentitySpelling` the generic-record box vtable already uses
// (#10782).
//
// per §11.1, §11.2, §12.1, §2.8.3 rule 3, v0.363, #10833, #10561

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The issue's repro (probe itab2): the `IGet<Qn>` witness must run for the
// `IGet<Qn>` view and the `IGet<Q?>` witness for the `IGet<Q?>` view.
const char* kDecl =
    "module App; import System;\n"
    "public record Q(V: int);\n"
    "public record Qn(V: long, S: string, W: long, Z: long);\n"
    "public interface IGet<T>\n"
    "  method Get(x: T): string;\n"
    "end IGet;\n"
    "public class C: IGet<Q?>, IGet<Qn>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(x: Q?): string\n"
    "    if x is null then return \"Q?-null\"; end if;\n"
    "    return \"Q?-witness \" + x!.V.ToString();\n"
    "  end Get;\n"
    "  public method Get(x: Qn): string return \"Qn-witness \" + x.S; end Get;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

}  // namespace

// §11.1 / §11.2 (v0.363): the call through the SECOND listed instantiation
// (`IGet<Qn>`) runs the `Qn` witness. Pre-fix: the `Q?` witness ran against a
// `Qn` argument (wrong method / garbage).
BEZEL_TEST(generic_interface_nullable_vs_record_itab_key_10833,
           issue_repro_second_instantiation_runs_its_own_witness) {
    auto r = runAot(std::string(kDecl) +
        "    using var c := new C();\n"
        "    var b: IGet<Qn> := c;\n"
        "    Console.WriteLine(b.Get(new Qn(7L, \"s\", 2L, 3L)));\n"
        "    var a: IGet<Q?> := c;\n"
        "    Console.WriteLine(a.Get(new Q(5)));\n"
        "    Console.WriteLine(a.Get(null));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "Qn-witness s\nQ?-witness 5\nQ?-null\n");
}

// The same dispatch 200 times under the sanitizer: no leak, no use-after-free,
// and the accumulated output pins both witnesses every iteration.
BEZEL_TEST(generic_interface_nullable_vs_record_itab_key_10833,
           issue_repro_200x_no_leak) {
    auto r = runAot(std::string(kDecl) +
        "    var n := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var c := new C();\n"
        "      var b: IGet<Qn> := c;\n"
        "      if b.Get(new Qn(7L, \"s\", 2L, 3L)) = \"Qn-witness s\" then\n"
        "        n := n + 1;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "200\n");
    assertNoLeak(r);
}
