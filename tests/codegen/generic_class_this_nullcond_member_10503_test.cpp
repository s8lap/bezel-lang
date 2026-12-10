// Codegen — #10503 / §14.1 *Generic declarations*, §7.5 *Null-conditional
// member access*, §26.4 *Type-parameter binding* (v0.361).
//
// THE DEFECT. A `?.` member read on a `this`-rooted chain inside a PLAIN
// GENERIC CLASS (`this.pn?.a` where `pn: Pair<V, K>?` inside
// `class Holder<K, V>`) read the member at the NAME-BOUND instantiation —
// the enclosing class's own parameter names — instead of the RECEIVER's
// substituted instantiation: the string member rendered as an EMPTY line and
// the int member as a POINTER FRAGMENT (exit 0).
//
// THE CAUSE. The `?.` spelling's storage-member path
// (`src/codegen/LlvmBackend_Exprs.cpp`, the `storageMemberOf` arm) computed
// the member's LAYOUT under the AMBIENT substitution, whose names are the
// ENCLOSING class's parameter names (`K`, `V` of `Holder`) — and those COLLIDE
// with the OWNER's (`K`, `V` of `Pair`), so `Pair`'s parameters bound to
// `Holder`'s arguments BY NAME: `Pair<int, string>` where the receiver is
// `Pair<string, int>`. A different layout, a different byte offset and a
// different member type.
//
// THE FIX. The receiver's INSTANTIATION is recovered the way the `.` spelling
// recovers it (`Emitter::fieldAddr`): the extension-block walk first, then the
// receiver's own static type — and the owner's parameters bind to the
// receiver's ARGUMENTS through the ONE routine both spellings use
// (`Emitter::receiverInstantiationSubst`): positionally for the receiver's own
// class (§26.4), through the inheritance clause for an ancestor (§12 / §14.1).
// §7.5 rule 2: "`x?.M` resolves `M` as `x.M` does".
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

// The issue's literal repro — a `?.` member read on a `this`-rooted chain
// inside a PLAIN GENERIC CLASS, with PERMUTED arguments (`Holder<int, string>`
// makes `pn` a `Pair<string, int>`, so `a` is the string and `b` the int).
// MEASURED pre-fix (r30-c1): an EMPTY line and a pointer fragment ("2462576")
// where the values are "hello" and "4".
BEZEL_TEST(generic_class_this_nullcond_member_10503,
           issue_10503_plain_generic_class_nullcond_spec_14_1) {
    JitResult r = runAot(R"BZL(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
class Holder<K, V>
  public pn: Pair<V, K>?;
  public constructor(x: Pair<V, K>) pn := x; end;
  public method G(): string => $"{this.pn?.a}";
  public method H(): string => $"{this.pn?.b}";
end Holder;
class C
  public static method Main(): int
    for var i in 0..<200 do
      if i = 199 then
        using var p := new Pair<string, int>("hello", 4);
        using var h := new Holder<int, string>(p);
        Console.WriteLine(h.G());
        Console.WriteLine(h.H());
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "hello\n4\n");
    assertNoLeak(r);
}

// A NESTED chain through `?.` — `this.mid?.inner?.b` — and the same member
// read through a LOCAL receiver. Both name the same receiver as the `.`
// spelling does (§7.5 rule 2), so both must read the member at the
// receiver's instantiation.
BEZEL_TEST(generic_class_this_nullcond_member_nested_10503,
           issue_10503_nested_and_local_nullcond_spec_7_5) {
    JitResult r = runAot(R"BZL(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
class Mid<K, V>
  public inner: Pair<K, V>?;
  public constructor(x: Pair<K, V>) inner := x; end;
end Mid;
class Holder<K, V>
  public pn: Pair<V, K>?;
  public mid: Mid<V, K>?;
  public constructor(x: Pair<V, K>, y: Mid<V, K>) pn := x; mid := y; end;
  public method N(): string => $"{this.mid?.inner?.a}";
  public method O(): string => $"{this.mid?.inner?.b}";
end Holder;
class C
  public static method Main(): int
    for var i in 0..<200 do
      if i = 199 then
        using var p := new Pair<string, int>("hello", 4);
        using var m := new Mid<string, int>(p);
        using var h := new Holder<int, string>(p, m);
        Console.WriteLine(h.N());
        Console.WriteLine(h.O());
        var q: Pair<string, int>? := p;
        Console.WriteLine($"{q?.a}");
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "hello\n4\nhello\n");
    assertNoLeak(r);
}
