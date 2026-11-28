// Spec-derived regression tests for issue #9494: spec §11.2 (v0.360) "A member
// **matches** an interface member when it is declared `public`, has the same
// name, ..."; §14.2 rule 1 (class) / rule 2 (record) require "matching
// members". The publicity clause was enforced on the enum path (#9398) but not
// on the class/record path: a `private` / `internal` member was accepted as the
// witness discharging an interface obligation.
//
// MEASURED on r30-c1, the issue's repro: `record R: IComparable<R>` with
// `private method CompareTo(other: R): int => 0;` compiled silently.
//
// Scope measured before the fix (the brief's gate): of 213 gtest/lit/corpus
// programs holding a private/internal/protected method or property, 0 are newly
// refused. A method with NO visibility keyword is unchanged (#9495 is separate).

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

BEZEL_TEST(sema_interface_public_witness_9494,
           record_private_compareto_is_rejected_spec_11_2) {
    auto r = runAot(R"bzl(module M;
record R: IComparable<R>
  private method CompareTo(other: R): int => 0;
end R;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "record `R` does not implement interface `IComparable`'s member "
           "`CompareTo`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "`public`"));
}

BEZEL_TEST(sema_interface_public_witness_9494,
           class_internal_witness_is_rejected_spec_11_2) {
    auto r = runAot(R"bzl(module M;
public interface IShow
  method Show(): int;
end IShow;
public class C: IShow
  internal method Show(): int => 1;
end C;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "class `C` does not implement interface `IShow`'s member `Show`"));
}

// Boundary control: a public witness is still admitted (200 iterations, ASan).
BEZEL_TEST(sema_interface_public_witness_9494,
           class_public_witness_is_admitted_spec_14_2) {
    auto r = runAotChecked(R"bzl(module M;
public interface IShow
  method Show(): int;
end IShow;
public class C: IShow
  public method Show(): int => 1;
end C;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var c := new C();
      var s: IShow := c;
      total := total + s.Show();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
