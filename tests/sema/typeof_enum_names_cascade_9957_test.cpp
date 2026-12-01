// fix #9957 (§17.10 / §8.1 / §22.6, stdlib §9.6, v0.361): a FAILED
// `typeof(E).EnumNames` element must not be followed by a CASCADE arity
// diagnostic on the loop variable.
//
// THE DEFECT (measured on the pre-fix base). The issue's repro drew TWO error
// lines for ONE mistake:
//
//   9:21: reflection is not yet implemented: 'typeof' (§17.10, #3819, #4630); deferred pending System.Reflection §11
//   10:10: the universal `Object.Equals` member takes 1 argument(s) but the call supplies 2 (§8.1)
//
// The FIRST is correct: §17.10's `typeof` is a known gap (the `Type` lattice of
// stdlib §2.13 has no compiler support — #3819 / #4630), so it is reported and
// it stays. The SECOND is a follow-on: with `typeof(Day).EnumNames` typeless,
// the `for` loop variable has no usable type, and the member call on it fell
// back to the §8.1 universal `Object` surface — whose `Equals` takes ONE
// argument — and blamed ARITY for a call that is a perfectly ordinary
// two-argument `string.Equals(other: string?, ignoreCase: bool): bool`
// (stdlib §9.6). The author of the report read the second line as their own
// mistake and rewrote a correct call before finding the real cause.
//
// THE FIX (one narrow suppression, no admission change). The §8.1
// universal-surface arity check now skips a receiver whose type did not
// resolve: `TypeRef::Kind::Error` is the "resolution failed; suppress cascade
// diagnostics" sentinel, and an expression with no recorded type at all is the
// same situation. §22.6's rule — a call that binds no declared form of the
// member is a compile error — cannot be applied to a value the compiler does
// not have a type for: the arity it would report is the UNIVERSAL surface's,
// not the receiver's.
//
// The program is still REFUSED (the §17.10 diagnostic is an error), so the
// admission surface is unchanged: ONE mistake, ONE diagnostic, at the real
// location.
//
// THE ORACLE.
//
//   * the rejection row pins the §17.10 diagnostic's EXACT text at its real
//     line:column, pins that it is the ONLY error line in the whole compile
//     (a cascade would make it two), and pins that the §8.1 universal-arity
//     wording is ABSENT;
//   * the suite's TWO named boundary controls pin that the suppression is
//     NARROW — a wrong-arity universal call on a receiver whose type IS known
//     is still refused with the §8.1 wording (so no admission flip), and a
//     type-name receiver (`Object.ReferenceEquals(o)`, #9021) is still
//     refused. Each names, in the comment above it, the PLAUSIBLE WRONG FIX
//     it catches.
//
// The ADMITTING TWIN of the repro's shape — the same two-argument `Equals`
// on a `string` — is GREEN on the base and on the tip, so it is a CORPUS
// CANDIDATE and not a gtest row (lane contract §7): it lives in
// `/var/tmp/bezel-scratch/r44-m05-9957/probes/corpus-candidates/`
// (`string_equals_ignore_case_two_args_admitted_9957.bzl`, with the deciding
// stdlib §9.6 sentence in that directory's HARVEST.md).

#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// §17.10's refusal — the ONE diagnostic the repro may draw.
const char* kTypeofNotImplemented =
    "reflection is not yet implemented: 'typeof' "
    "(\xC2\xA7""17.10, #3819, #4630); deferred pending System.Reflection "
    "\xC2\xA7""11";

// The CASCADE the repro must no longer draw: the §8.1 universal-surface arity
// wording, which blames arity for a call whose receiver had no type.
const char* kArityCascade =
    "the universal `Object.Equals` member takes 1 argument(s) but the call "
    "supplies 2 (\xC2\xA7""8.1)";

// The §8.1 universal-surface arity wording in its own right — the one a
// KNOWN receiver's wrong-arity call must still draw (control row).
const char* kArityEqualsZero =
    "the universal `Object.Equals` member takes 1 argument(s) but the call "
    "supplies 0 (\xC2\xA7""8.1)";

// The #9021 type-name receiver's wrong-arity wording (control row).
const char* kArityReferenceEquals =
    "the universal `Object.ReferenceEquals` member takes 2 argument(s) but "
    "the call supplies 1 (\xC2\xA7""8.1)";

// One line of the driver's captured stderr: "<path>:<line>:<col>: <text>".
struct DiagLine {
    std::uint32_t line = 0;
    std::string text;
};

// The driver's rejection stderr is packed into ONE `Diagnostic` (see
// support/aot_result_asserts.hpp), so the diagnostic COUNT is a LINE count
// over that blob, not a `Diagnostic`-entry count.
std::vector<DiagLine> diagnosticLines(const bezel::test::JitResult& r) {
    std::vector<DiagLine> out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string raw;
        while (std::getline(in, raw)) {
            const std::size_t c1 = raw.find(':');
            if (c1 == std::string::npos) continue;
            const std::size_t c2 = raw.find(':', c1 + 1);
            if (c2 == std::string::npos) continue;
            const std::size_t c3 = raw.find(':', c2 + 1);
            if (c3 == std::string::npos) continue;
            DiagLine dl;
            dl.line = static_cast<std::uint32_t>(std::strtoul(
                raw.substr(c1 + 1, c2 - c1 - 1).c_str(), nullptr, 10));
            dl.text = raw.substr(c3 + 1);
            if (!dl.text.empty() && dl.text[0] == ' ') dl.text.erase(0, 1);
            out.push_back(dl);
        }
    }
    return out;
}

// A warning / note line carries its severity as a prefix; an error line does
// not (Driver.cpp's `renderDiagnostic`).
bool isErrorLine(const DiagLine& dl) {
    return dl.text.rfind("warning: ", 0) != 0 &&
           dl.text.rfind("note: ", 0) != 0;
}

// How many ERROR diagnostics the driver reported in all.
std::size_t errorLineCount(const bezel::test::JitResult& r) {
    std::size_t n = 0;
    for (const auto& dl : diagnosticLines(r))
        if (isErrorLine(dl)) ++n;
    return n;
}

// The EXACT text of the error diagnostic reported at `line`.
std::string errorTextAtLine(const bezel::test::JitResult& r,
                            std::uint32_t line) {
    for (const auto& dl : diagnosticLines(r))
        if (dl.line == line && isErrorLine(dl)) return dl.text;
    return std::string();
}

// The issue's repro, verbatim (issue #9957).
const char* kRepro = R"(module Probe.TypeofEquals;

enum Day
  Mon, Tue;
end Day;

public class Program
  public static method Main()
    for var name in typeof(Day).EnumNames do
      if name.Equals("mon", ignoreCase := true) then
        Console.WriteLine(name);
      end;
    end;
  end Main;
end Program;
)";

}  // namespace

// ---------------------------------------------------------------------------
// The rejection row: ONE diagnostic, at the real location, naming the cause.
// ---------------------------------------------------------------------------

// The `for` line is line 9 of the repro; the `Equals` call is line 10.
BEZEL_TEST(typeof_enum_names_cascade_9957,
           failed_typeof_element_draws_only_the_typeof_error) {
    auto r = runAot(kRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The §17.10 diagnostic, at the real location, with its exact text.
    BEZEL_EXPECT_EQ(errorTextAtLine(r, 9), kTypeofNotImplemented);
    // EXACTLY ONE error in the whole compile: the cascade would make it two.
    BEZEL_EXPECT_EQ(errorLineCount(r), std::size_t{1});
    // The §8.1 universal-arity cascade is ABSENT — both by count and by text.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kArityCascade), 0);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kArityCascade));
    // The §17.10 diagnostic is drawn ONCE (it is not doubled either).
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kTypeofNotImplemented), 1);
}

// ---------------------------------------------------------------------------
// The control rows: the suppression is NARROW.
// ---------------------------------------------------------------------------

// A wrong-arity universal call on a receiver whose type IS known is still
// refused — the §8.1 wording, exactly as before the fix. (NO ADMISSION FLIP.)
//
// THE PLAUSIBLE WRONG FIX THIS CATCHES: suppressing the §8.1
// universal-surface arity check for EVERY receiver — dropping the check, or
// suppressing it whenever the receiver is not a primitive — would make this
// program COMPILE (exit 0) instead of being refused, so the §8.1 arity axis
// would be gone for every user type.
BEZEL_TEST(typeof_enum_names_cascade_9957,
           wrong_arity_on_a_known_receiver_is_still_refused) {
    auto r = runAot(R"(module M;

public class Program
  public static method Main(): int
    var o: Object := 5;
    var b := o.Equals();
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kArityEqualsZero));
    BEZEL_EXPECT_EQ(errorLineCount(r), std::size_t{1});
}

// A TYPE-NAME receiver has no value type BY CONSTRUCTION, so its arity is
// checked exactly as before (#9021) — the suppression does not reach it.
//
// THE PLAUSIBLE WRONG FIX THIS CATCHES: reading a TYPE NAME's absent value
// type as an UNRESOLVED type — i.e. suppressing the check whenever the
// receiver's expression type is absent, which is true of every type name
// (the bare `Object`, the qualified `System.Object`, a nested type) — would
// make this program COMPILE (exit 0) instead of being refused, so the §8.1
// universal SURFACE's static arity would be gone.
BEZEL_TEST(typeof_enum_names_cascade_9957,
           type_name_receiver_arity_is_still_refused) {
    auto r = runAot(R"(module M;

public class Program
  public static method Main(): int
    var o: Object := 5;
    var b := Object.ReferenceEquals(o);
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kArityReferenceEquals));
    BEZEL_EXPECT_EQ(errorLineCount(r), std::size_t{1});
}

// The ADMITTING TWIN of the repro's shape — the same two-argument `Equals`
// on a `string` (stdlib §9.6 declares
// `Equals(other: string?, ignoreCase: bool): bool`) — is GREEN on the base and
// on the tip, so as a gtest row it would pin nothing about this fix. It is a
// CORPUS CANDIDATE:
// `/var/tmp/bezel-scratch/r44-m05-9957/probes/corpus-candidates/
//  string_equals_ignore_case_two_args_admitted_9957.bzl` (with the deciding
// spec sentence in that directory's HARVEST.md).

