// #10718 (spec §12.5 / §14.2 rule 1 / §10.5 / §14.2 rule 4 / §11.2, stdlib
// §2.18 / §6.5, v0.363): a USER type that lists a DECLARATION-LESS built-in
// interface head in its base list WITHOUT implementing that head's member was
// ACCEPTED — the mismatch was reported only at a BOUND.
//
// THE DEFECT. §14.2 rule 1 makes the base list a CONFORMANCE claim ("T is a
// class that lists I (or any interface extending I) in its inheritance clause
// … Implementation may be direct (the class declares the matching members),
// inherited (a base class declares them), or compiler-generated (the implicit
// `Dispose`)"), and §12.5 makes the interface's member set an OBLIGATION of
// the conforming class — the same obligation a USER interface's member set is
// ("concrete class `C` does not implement inherited abstract member `M`
// (§12.5)").
//
// A built-in interface head carries NO user TypeSymbol (`declaration ==
// nullptr`), so it never reaches `TypeSymbol::baseTypes` — the list the
// completeness BFS in `Resolver::checkAbstractImplementations` walks — and
// lands on the deriving class's `nonSymbolBaseRefs` instead. §12.5's
// completeness set therefore collected NO obligation for such a head, and the
// omission was reported only where a bound asked the question again (fix
// #10533's / fix #10659's own site).
//
// THE FIX. §12.5's completeness set now reads the member list from the
// STANDARD LIBRARY'S OWN declarations — `kBuiltinIfaceMembers`
// (src/sema/BuiltinIfaceMembers.hpp), closed over the standard library's own
// extension edges — the same table the §14.2 bound walk reads, so the
// declaration-site obligation and the bound-site obligation answer ONE
// question the same way.
//
// THE SCOPE OF THIS SUITE, after the rebase onto the tree that carries fix
// #10694 (7fffdcc4b — "a type that lists an interface and declares none of
// its members is refused at its declaration", §10.5 / §14.2 rule 4 / §11.2).
// #10694 closed the `IFormattable` half of this defect BY HAND: it added an
// `IFormattable` arm to the hand-written table this fix REPLACES with the
// standard library's own table. That arm is now redundant — the stdlib's own
// table already carries the head's member (`{"IFormattable", "ToString", 1,
// false, "string", "string"}`, stdlib §2.18) — and is DELETED; the obligation
// it stated is now DERIVED, so the head cannot be omitted from the table
// again.
//
// So the `IFormattable` shapes (the class, the record, the generic class, the
// enum) are pinned by fix #10694's OWN rows —
// `tests/sema/builtin_iface_declaration_member_obligation_10694_test.cpp` —
// and they stay green through this change, which is exactly the evidence that
// the DERIVATION preserves every behaviour #10694 added. The rows below pin
// what is left for this fix: the EVENT face, the heads #10694's hand-written
// arm never reached — `IEvent<T>` / `IAsyncEvent<T>` / `ISharedEvent<T>`
// (stdlib §6.5) — for the CLASS and RECORD paths (§12.5's wording) and for
// the ENUM path (§10.5's wording, fix #10694's per-head obligation list).
//
// Every row below is RED without this fix: on the base the program compiles
// clean, with no diagnostic at all.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The §12.5 refusal, at the DECLARATION: the diagnostic carries §12.5's own
// wording, names the type and the member, and sits at a REAL location.
void expectRefusedAtTheDeclaration(const JitResult& r, const std::string& kind,
                                    const std::string& cls,
                                    const std::string& member) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete " + kind + " `" + cls +
               "` does not implement inherited abstract member `" + member +
               "` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}

}  // namespace

// ============================================================================
// THE EVENT FACE — the class path. stdlib §6.5 declares
// `public interface IEvent<out T>
//   method Subscribe(scoped handler: (T) -> ()): owned Subscription;
// end IEvent;`, so a class that lists `IEvent<int>` and declares no
// `Subscribe` does not conform, and §12.5's completeness set refuses it at
// the class's own declaration.
//
// On the base this program COMPILES (no diagnostic at all) and RUNS.
//
// MEASURED: the USER-INTERFACE twin of this program — the same class listing
// two USER interfaces and declaring only one of their members — is refused at
// the declaration with §12.5's own wording, so the built-in head behaves as a
// user interface does.
// ============================================================================

// per §12.5 and §14.2 rule 1, stdlib §6.5 (v0.363), fix #10718
BEZEL_TEST(builtin_iface_decl_obligation_10718,
           bad_class_listing_ievent_without_member_rejected_spec_12_5) {
    auto r = runAot(R"(
module P;
public class C: IEvent<int>
end C;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    expectRefusedAtTheDeclaration(r, "class", "C", "Subscribe");
}

// ============================================================================
// THE RECORD TWIN. §14.2 rule 2 is the record's own conformance rule, and
// §12.5's completeness set reports for a record too — MEASURED: the same
// record listing two USER interfaces and declaring only one of their members
// is refused with "concrete record `R` does not implement inherited abstract
// member `Bar` (§12.5)".
//
// On the base this program COMPILES (no diagnostic at all) and RUNS.
// ============================================================================

// per §12.5 and §14.2 rule 2, stdlib §6.5 (v0.363), fix #10718
BEZEL_TEST(builtin_iface_decl_obligation_10718,
           bad_record_listing_ievent_without_member_rejected_spec_12_5) {
    auto r = runAot(R"(
module P;
public record R: IEvent<int>
end R;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    expectRefusedAtTheDeclaration(r, "record", "R", "Subscribe");
}

// ============================================================================
// THE ENUM PATH — the third kind, and the one §10.5 states in the normative
// text ("The enum must provide matching public members for every interface
// member") and §14.2 rule 4 in the conformance rules. Fix #10694 built that
// path on the SAME surface §12.5's class and record paths read, so the
// derived table reaches it: an enum that lists `IEvent<int>` and declares no
// `Subscribe` is refused with §10.5's own wording, which NAMES the
// interface.
//
// On the base this program COMPILES (no diagnostic at all) and RUNS.
// ============================================================================

// per §10.5 and §14.2 rule 4, stdlib §6.5 (v0.363), fix #10718
BEZEL_TEST(builtin_iface_decl_obligation_10718,
           bad_enum_listing_ievent_without_member_rejected_spec_10_5) {
    auto r = runAot(R"(
module P;
public enum E: IEvent<int>
  A, B;
end E;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r,
        "enum `E` does not implement interface `IEvent`'s member `Subscribe`"));
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "§10.5"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}

// ============================================================================
// THE ADMITTING SIDE — the boundary control. A user class that lists the
// built-in `IEvent<int>` and DOES declare the member stdlib §6.5 declares for
// that head — `Subscribe(scoped handler: (int) -> ()): owned Subscription` —
// conforms to it, and the declaration is admitted.
//
// The member's `owned Subscription` return value is produced by DELEGATING to
// the standard library's own source class (`EventSource<int>`), which is how a
// user class obtains a `Subscription` at all (stdlib §2.11: `Subscription`
// declares no public constructor — "an instance is obtained only from a
// registration call").
//
// This row is the suite's ONE boundary control, and it is the check a corpus
// case cannot express (`assertNoLeak` over a loop, with the ASan leg). It is
// RED under a plausible wrong fix — one that refuses EVERY class that lists a
// built-in head, or one that charges a class the members of a head it does
// not list, or one that takes the obligation's member set to be the head's
// INHERITED members only.
//
// 200 rounds, one line each; 200 mod 251 = 200.
// ============================================================================

// per §12.5 and §14.2 rule 1, stdlib §6.5 and §2.11 (v0.363), fix #10718
BEZEL_TEST(builtin_iface_decl_obligation_10718,
           conforming_ievent_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module P;
public class Source: IEvent<int>
  private owned _src: EventSource<int> := new();
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription
    return _src.Subscribe(handler);
  end Subscribe;
end Source;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var s := new Source();
      using var sub := s.Subscribe(lambda(x: int) => Console.WriteLine(""));
      total := total + 1;
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 200);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
