// fix #9719 (§28.9 *Runtime-managed types* / §28.3 *Unbound owned temporaries*
// / §35.3 *Case construction* / §9.7 *Records*, v0.360): the `string` payload
// of a value-like choice leaked when the choice was HELD by a record field
// or handed to an `owned` / plain parameter that never let it outlive the
// call. §28.9: a runtime-managed reference is released once, when its LAST
// holder lets go; none of the holders below discharged it.
//
// THE DEFECTS (MEASURED on r30-c1 @ 3e80f557e, 200 iterations,
// `bezelc --sanitize=address`): every row below leaked 7290 B / 400
// allocations, while the local-only twin (`var sh := Shape.Named(...);` and
// nothing else) is clean.
//
//  * a CHOICE LOCAL passed to the positional field of a record local
//    (`var w := new RW(sh, 1)`): the synthesized constructor stores the choice
//    raw, the escape walk read the construction argument as an ESCAPE, so
//    `sh`'s own scope-end release never armed (the choice twin of #5855's
//    string-local borrow). FIX: the record BORROWS `sh` under the same three
//    conditions (call-bounded record, source never written).
//  * a FRESH choice construction as the field (`new RW(Shape.Named("p" + …),
//    1)`): `isFreshRecordConstructionOfExactType` declined every choice
//    component. FIX: a copyable choice built by a case construction of +1
//    producers / literals is fresh (#9517's `isFreshChoiceCaseConstruction`).
//  * a FRESH value-shaped temporary passed as an ARGUMENT — to an `owned`
//    choice parameter (`Use(owned sh: Shape)`), or to a plain parameter — is an
//    unbound owned temporary nothing discharged. FIX: the caller releases it
//    after the call when the callee's body provably lets no copy outlive the
//    call (`freshTempArgNonEscaping`, the #5855 / #9442 body walk), the leak
//    direction otherwise.
//
// NOT FIXED HERE (issue #9719's SECOND holder): an ARRAY ELEMENT
// (`arr.Add(sh)`). That needs a paired retain / release element policy at
// every mutation path (#9543's uniform +1); see the commit message.
//
// ORACLE. `runAotChecked` (LeakSanitizer ON): exact stdout and 0 leaked
// allocations / bytes; every row loops 200 times.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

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
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

const char* kTypes =
    "module M; import System; "
    "public choice Shape Circle(r: int), Named(n: string); end Shape; "
    "public choice Wrap Plain(k: int), Inner(s: Shape); end Wrap; "
    "public record RW(sh: Shape, k: int); "
    "public record RO(rw: RW, z: int); "
    "public record RWr(w: Wrap, k: int); "
    "public record RS(s: string, k: int); ";

// `statics` are extra members of `Program`; `body` runs once per pass of a
// 200-pass loop with `i` the pass and `total` the running sum.
std::string withMain(const std::string& statics, const std::string& body) {
    return std::string(kTypes) +
           "public class Program " + statics +
           "  public static method Main() "
           "    var i := 0; "
           "    var total := 0; "
           "    while i < 200 do " + body +
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(total); "
           "  end Main; "
           "end Program;";
}

} // namespace

// Row 1 — THE ISSUE'S REPRO 1 (a field of a record local): the choice local
// `sh` is borrowed by the call-bounded record `w`; `sh`'s own release is the
// last one (§28.9).
BEZEL_TEST(choice_payload_holders_9719,
           record_local_field_holds_choice_local_released_once_spec_28_9) {
    auto r = runAotChecked(withMain(
        "",
        "      var sh := Shape.Named(\"p\" + i.ToString()); "
        "      var w := new RW(sh, 1); "
        "      total := total + w.k; "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// Row 2 — the SAME choice local held by TWO call-bounded records: one
// release, at `sh`'s scope end, after both records are gone.
BEZEL_TEST(choice_payload_holders_9719,
           two_record_locals_borrow_one_choice_local_spec_28_9) {
    auto r = runAotChecked(withMain(
        "",
        "      var sh := Shape.Named(\"p\" + i.ToString()); "
        "      var a := new RW(sh, 1); "
        "      var b := new RW(sh, 2); "
        "      total := total + a.k + b.k; "));
    didNotCrash(r, 0, "600\n");
    assertNoLeak(r);
}

// Row 3 — a FRESH choice construction as the record's field: the record owns
// the payload and its scope-end string-field walk releases it.
BEZEL_TEST(choice_payload_holders_9719,
           record_local_field_holds_fresh_choice_construction_spec_28_9) {
    auto r = runAotChecked(withMain(
        "",
        "      var w := new RW(Shape.Named(\"p\" + i.ToString()), 1); "
        "      total := total + w.k; "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// Row 4 — a record of a record of a fresh choice: the walker recurses through
// the nested record into the choice component.
BEZEL_TEST(choice_payload_holders_9719,
           record_of_record_holds_fresh_choice_construction_spec_28_9) {
    auto r = runAotChecked(withMain(
        "",
        "      var o := new RO(new RW(Shape.Named(\"p\" + i.ToString()), 1), 2); "
        "      total := total + o.z; "));
    didNotCrash(r, 0, "400\n");
    assertNoLeak(r);
}

// Row 5 — a choice-in-choice fresh component of a record field.
BEZEL_TEST(choice_payload_holders_9719,
           nested_choice_in_record_field_fresh_construction_spec_28_9) {
    auto r = runAotChecked(withMain(
        "",
        "      var r := new RWr(Wrap.Inner(Shape.Named(\"p\" + i.ToString())), 1); "
        "      total := total + r.k; "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// Row 6 — THE ISSUE'S REPRO 3 (an `owned` parameter that falls off the end of
// the body): the callee never discharges it (a choice has no disposer, §9.7),
// so the caller releases the construction it passed.
BEZEL_TEST(choice_payload_holders_9719,
           owned_choice_param_falls_off_end_released_by_caller_spec_28_9) {
    auto r = runAotChecked(withMain(
        "  public static method Use(owned sh: Shape): int "
        "    return 1; "
        "  end Use; ",
        "      total := total + Use(Shape.Named(\"p\" + i.ToString())); "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// Row 7 — an `owned` parameter READ by a `case` (its payload binding is an
// alias, not an escape): still released once, by the caller.
BEZEL_TEST(choice_payload_holders_9719,
           owned_choice_param_read_by_case_released_by_caller_spec_28_9) {
    auto r = runAotChecked(withMain(
        "  public static method Use(owned sh: Shape): int "
        "    var k := 0; "
        "    case sh of "
        "      Named(n) => k := n.Length, "
        "      Circle(r) => k := r "
        "    end case; "
        "    return k; "
        "  end Use; ",
        "      total := total + Use(Shape.Named(\"p\" + i.ToString())); "));
    // `p0`..`p9` are 2 chars, `p10`..`p99` 3, `p100`..`p199` 4.
    didNotCrash(r, 0, "690\n");
    assertNoLeak(r);
}

// Row 8 — an `owned` parameter FORWARDED to another `owned` parameter that
// itself lets it go: the onward pass answers by the inner callee's verdict.
BEZEL_TEST(choice_payload_holders_9719,
           owned_choice_param_forwarded_to_owned_param_spec_28_9) {
    auto r = runAotChecked(withMain(
        "  public static method Use2(owned sh: Shape): int "
        "    return 1; "
        "  end Use2; "
        "  public static method Use(owned sh: Shape): int "
        "    return Use2(sh); "
        "  end Use; ",
        "      total := total + Use(Shape.Named(\"p\" + i.ToString())); "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// Row 9 — a fresh choice construction passed to a PLAIN (borrowed) parameter.
BEZEL_TEST(choice_payload_holders_9719,
           fresh_choice_temp_to_plain_param_released_by_caller_spec_28_3) {
    auto r = runAotChecked(withMain(
        "  public static method Use(sh: Shape): int "
        "    return 1; "
        "  end Use; ",
        "      total := total + Use(Shape.Named(\"p\" + i.ToString())); "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// Row 10 — a fresh RECORD construction passed to a plain parameter.
BEZEL_TEST(choice_payload_holders_9719,
           fresh_record_temp_to_plain_param_released_by_caller_spec_28_3) {
    auto r = runAotChecked(withMain(
        "  public static method Use(r: RS): int "
        "    return r.k; "
        "  end Use; ",
        "      total := total + Use(new RS(\"p\" + i.ToString(), 1)); "));
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// CONTROL (green on the base) — the NON-managed variant: a `Circle` carries
// no `string`, so nothing is released at any of the holders and the program
// must stay clean (a release of a non-pointer payload would crash).
BEZEL_TEST(choice_payload_holders_9719,
           control_circle_variant_through_every_holder_spec_28_9) {
    auto r = runAotChecked(withMain(
        "  public static method Use(owned sh: Shape): int "
        "    return 1; "
        "  end Use; ",
        "      var sh := Shape.Circle(i); "
        "      var w := new RW(sh, 1); "
        "      var v := new RW(Shape.Circle(i), 1); "
        "      total := total + w.k + v.k + Use(Shape.Circle(i)); "));
    didNotCrash(r, 0, "600\n");
    assertNoLeak(r);
}
