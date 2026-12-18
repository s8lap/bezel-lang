// Spec-derived regression tests for issue #10694 — a type that lists an
// interface in its conformance clause and declares NONE of that interface's
// members is ADMITTED at its declaration (an enum, a class or a record)
// (spec §10.5 / §14.2 rules 1, 2 and 4 / §11.2 / Appendix C, v0.362).
//
// THE RULE. Spec §10.5 *Restrictions* (v0.362): "An enum may implement one
// or more interfaces. The interface names appear after the underlying type (if
// any) following a colon. The enum must provide matching public members for
// every interface member". Spec §14.2 *Interface conformance* rule 4 (v0.362):
// "**T is an enum** that lists I (or any interface extending I) in its
// inheritance clause and declares the matching public members (§10.5)"; rule 1
// (class): "**T is a class** that lists I (or any interface extending I) in its
// inheritance clause … Implementation may be direct (the class declares the
// matching members), inherited (a base class declares them), or
// compiler-generated (the implicit `Dispose`)"; rule 2 (record): "**T is a
// record** that lists I (or any interface extending I) in its inheritance
// clause and declares matching members". Spec §11.2 *Interface declaration*
// (v0.362): "A class implements an interface implicitly: by declaring matching
// public members". Spec Appendix C *Compiler-Enforced Invariants* (v0.362) lists
// the enum's member requirement among the compiler-enforced invariants: "An
// enum implementing an interface must provide matching public members for every
// interface member; an interface declaring a settable property or indexer
// member is unconformable by any value kind — enums included".
//
// THE HEAD. stdlib §2.18 (v0.362) declares the member the rule means:
//   public interface IFormattable
//     method ToString(format: string): string;
//   end IFormattable;
// `IFormattable` is a DECLARATION-LESS built-in head (it has no user
// `TypeSymbol` — `common::kBuiltinInterfaceHeads`, src/common/BuiltinRegistry.cpp),
// so the standard library's member set for it is stated in the compiler's own
// table and not read from a user interface symbol.
//
// WHAT WAS BROKEN. Two sites of the SAME obligation, in
// `Resolver::checkAbstractImplementations` (src/sema/TypeResolution_Checks.cpp):
//
//   (1) The built-in head's member set is stated, for this check, in the
//       table `builtinInterfaceAbstractSurface`, and the table omitted
//       `IFormattable` — its own comment claimed "`IFormattable` (§18.5's own
//       admission check)", which is a USE-site check (§18.5 refuses a format
//       spec on a non-conforming operand) mistaken for a DECLARATION-site
//       check. So a class or a record listing `IFormattable` carried NO
//       obligation at all, while the same shape over another built-in head
//       (`IEnumerable<char>`) was refused with §12.5's wording.
//
//   (2) The ENUM path never read the built-in surface: it skips the
//       `abstractNames` / `abstractArities` report loops the class/record path
//       reads (it reports its own missing witness in the USER-INTERFACE
//       obligation loop, which is fed by the interfaces that carry a user
//       `TypeSymbol` — a built-in head has none). So an enum listing ANY
//       built-in head was admitted with no obligation at all.
//
// MEASURED on the base (r30-c1 = 0170a3717), the issue's repro verbatim —
//
//   module M;
//   public enum E: IFormattable
//     A, B;
//   end E;
//   public class Program
//     public static method Main(): int
//       Console.WriteLine("ok");
//       return 0;
//     end Main;
//   end Program;
//
// — COMPILED CLEAN (exit 0, no diagnostic at all). The same declaration with
// `class C: IFormattable` and with `record R: IFormattable` compiled clean as
// well, and so did `enum E: IEnumerable<int>` (the second site's shape).
//
// WHY IT MATTERS. A generic body bounded `where T: IFormattable` may call
// `x.ToString("F2")` on a candidate that has no such member — the severity
// #10533 records — and the declaration-level check is the cheaper place to
// catch it: as it stood, the compiler caught it only when a BOUND named the
// interface, and accepted the declaration otherwise.
//
// THE FIX. The built-in head's member set reaches the DECLARATION check for
// every kind that lists it: the table states `IFormattable`'s member
// (`ToString`, one parameter — the formattability face is NOT one of
// `Object`'s virtual-member spellings, §8.1, so the slot's `ToString()` does
// not discharge it), and the enum path reads the same table and reports a
// missing member with §10.5's own wording (which NAMES the interface). No new
// wording: the class/record path keeps §12.5's, the enum path keeps the
// §10.5 / §14.2 rule 4 one, and the property twin keeps §11.2 / §23's.
//
// The rows below are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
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
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// THE ISSUE'S REPRO, VERBATIM. An enum that lists `IFormattable` and declares
// NONE of its members is REFUSED at its DECLARATION, with the enum's own
// §10.5 / §14.2 rule 4 wording (which names the interface).
//
// RED WITHOUT THE FIX: on the base compiler the program compiled and ran
// (exit 0, no diagnostic), so `r.ran` was true and this row failed.
BEZEL_TEST(sema_builtin_iface_declaration_member_obligation_10694,
           enum_iformattable_missing_member_is_rejected_spec_10_5) {
    auto r = runAot(R"bzl(module M;
public enum E: IFormattable
  A, B;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "enum `E` does not implement interface `IFormattable`'s member "
        "`ToString`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§10.5"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§14.2 rule 4"));
}

// THE CLASS TWIN. §14.2 rule 1: the class that lists the head declares the
// head's members; §12.5's completeness check refuses the one that does not.
//
// RED WITHOUT THE FIX: the program compiled clean on the base.
BEZEL_TEST(sema_builtin_iface_declaration_member_obligation_10694,
           class_iformattable_missing_member_is_rejected_spec_12_5) {
    auto r = runAot(R"bzl(module M;
public class C: IFormattable
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "concrete class `C` does not implement inherited abstract member "
        "`ToString` (§12.5)"));
}

// THE RECORD TWIN. §14.2 rule 2: the record that lists the head declares the
// head's members.
//
// RED WITHOUT THE FIX: the program compiled clean on the base.
BEZEL_TEST(sema_builtin_iface_declaration_member_obligation_10694,
           record_iformattable_missing_member_is_rejected_spec_12_5) {
    auto r = runAot(R"bzl(module M;
public record R: IFormattable
end R;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "concrete record `R` does not implement inherited abstract member "
        "`ToString` (§12.5)"));
}

// THE GENERIC CLASS TWIN. The obligation does not depend on the type's own
// parameters: a class listing the head owes the head's members at every
// instantiation (§14.1's per-instantiation reading does not weaken the
// DECLARATION's own obligation).
//
// RED WITHOUT THE FIX: the program compiled clean on the base.
BEZEL_TEST(sema_builtin_iface_declaration_member_obligation_10694,
           generic_class_iformattable_missing_member_is_rejected_spec_12_5) {
    auto r = runAot(R"bzl(module M;
public class C<T>: IFormattable
end C;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "concrete class `C` does not implement inherited abstract member "
        "`ToString` (§12.5)"));
}

// THE SECOND SITE'S SHAPE: the ENUM over a built-in head OTHER than
// `IFormattable` — the §4.12 enumeration head. The enum path read no built-in
// head at all, so this one was admitted too.
//
// RED WITHOUT THE FIX: the program compiled clean on the base.
BEZEL_TEST(sema_builtin_iface_declaration_member_obligation_10694,
           enum_ienumerable_missing_member_is_rejected_spec_10_5) {
    auto r = runAot(R"bzl(module M;
public enum E: IEnumerable<int>
  A, B;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "enum `E` does not implement interface `IEnumerable`'s member "
        "`GetEnumerator`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§10.5"));
}

// THE BOUNDARY CONTROL — the obligation, DISCHARGED. The SAME declaration
// with the head's member declared: the enum conforms (§11.2's match on the
// name, the arity and the publicity), the program compiles, RUNS, and prints
// the value the format dispatch reaches.
//
// This row is the suite's ONE boundary control (lane contract §7): the
// corpus runner has no leak oracle, so it cannot express the 200-iteration
// ASan / LSan check this row carries. It is RED under a plausible wrong fix —
// one that refuses EVERY declaration listing a built-in head (a predicate
// broad enough to take the obligation's member set to be the head's WHOLE
// surface, or one that took the enum's obligation to be the Object slot's
// `ToString()` rather than the head's `ToString(format: string)`) — and it is
// GREEN on the base, where the same program is admitted (the base admits it
// for the wrong reason: it reads no obligation at all).
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the `Array<E>` allocated per
// iteration is 200 heap blocks, and a per-iteration leak would show up as 200
// leaked allocations rather than hiding under the sanitizer's noise.
BEZEL_TEST(sema_builtin_iface_declaration_member_obligation_10694,
           enum_iformattable_conforming_is_admitted_spec_10_5) {
    auto r = runAotChecked(R"bzl(module M;
public enum E: IFormattable
  A, B;
  public method ToString(format: string): string => "E:" + format;
end E;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var a := new Array<E>(2, E.A);
      total := total + a[0].ToString("C2").Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations x the 4 characters of "E:C2".
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n"));
    assertNoLeak(r);
}
