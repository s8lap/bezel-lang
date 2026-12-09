// Codegen — #10432 / §26.4 *Type-parameter binding*, §7.5 *Null-conditional
// member access*, §7.8 *Null-forgiving operator* (v0.361).
//
// THE DEFECT. A NULLABLE member chain through `this` inside a PERMUTED generic
// extension block (`extension Holder<V, K>` over `class Holder<K, V>`) read the
// member at the BLOCK's name-keyed substitution, not at the receiver's
// instantiation: `this.pn!.Bv` and `this.pn?.Bv` printed "hello" where the
// member's value was `4` (`Pair<V, K>` at `Holder<int, string>` is
// `Pair<string, int>`, so `Bv` is `int`).
//
// THE CAUSE. The chain walker (`extensionChainRootedAtThis` /
// `extensionReceiverChainType`) stepped only through a `ast::MemberAccessExpr`
// over a field or a property. The null-forgiving `!`
// (`ast::PostfixBangExpr`) and the null-conditional `?.`
// (`ast::NullCondMemberExpr`) are part of the chain's SPELLING, not its end
// (§7.8: "`x!` asserts non-nullness … the result is the non-nullable form of
// the expression"; §7.5 rule 2: "`x?.M` resolves `M` as `x.M` does"), so
// either one ENDED the walk with null. The consumer then fell back to sema's
// type, which spells the member's owner in the OWNER's parameter names
// (`Pair<V, K>`) — and the block's name-keyed substitution resolves those names
// to the BLOCK's arguments, the wrong instantiation under a PERMUTED head.
//
// THE FIX. The walker steps through the `!` and the `?.` as well: the `!`
// reads the operand's type and drops the nullability (§7.8), and the `?.`
// reads the member's type and LIFTS it to nullable (§7.5: "The result type is
// always nullable"). The `?.` spelling's getter path types its receiver by the
// SAME walk the `.` spelling uses, and the interpolation hole of a `?.` chain
// takes the walk's type — so the hole's type and the loaded value agree by
// construction.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, no leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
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

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal repro — a PERMUTED generic extension block over a
// nullable member chain (`this.pn!.Bv`, `this.pn?.Bv`, `this.pn!.b`).
// MEASURED pre-fix (r30-c1): "hello" / "hello" / "hello" — every line read the
// member at the block's name-keyed substitution, so the INT member was read as
// the STRING the name-bound substitution names.
BEZEL_TEST(generic_ext_null_chain_this_10432,
           issue_10432_permuted_nullable_chain_spec_26_4) {
    JitResult r = runAot(R"BZL(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
  public property Bv: V => this.b;
end Pair;
class Holder<K, V>
  public pn: Pair<V, K>?;
  public constructor(x: Pair<V, K>) pn := x; end;
end Holder;
extension Holder<V, K>
  public method F(): string => $"{this.pn!.Bv}";
  public method G(): string => $"{this.pn?.Bv}";
  public method H(): string => $"{this.pn!.b}";
end;
class C
  public static method Main(): int
    for var i in 0..<200 do
      if i = 199 then
        using var p := new Pair<string, int>("hello", 4);
        using var h := new Holder<int, string>(p);
        Console.WriteLine(h.F());
        Console.WriteLine(h.G());
        Console.WriteLine(h.H());
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "4\n4\n4\n");
    assertNoLeak(r);
}
