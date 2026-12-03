// Codegen — #10080 / §14.2 *Type-parameter bounds*, §28 *Disposal* (§28.9
// runtime-managed values), §28.3 (v0.361).
//
// THE DEFECT. A `string` produced by a RECORD method and returned through a
// GENERIC-INTERFACE bound leaked one reference per call:
//
//     public interface IGet<T>  method Get(x: T): T;  end IGet;
//     public record R(tag: string): IGet<string>
//       public method Get(x: string): string return x + tag; end Get;
//     end R;
//     static method DS<E>(e: E): string where E: IGet<string>
//       return e.Get("x"); end DS;
//
// §14.2 puts the bound's members on `E`'s surface, and a record is a sealed
// VALUE type (§9.6), so the bound call is DEVIRTUALISED to the record's own
// `Get` — whose ReturnStmt lowering hands its caller exactly +1 (§28.3's
// callee-side rule). The generic body's `return` then minted a SECOND +1 on
// top of it: the return site's producer test classifies a call by the CALLEE's
// DECLARED return type, and at a generic-interface bound that declared type
// is the INTERFACE's bare type parameter (`Get(x: T): T`), not a `string`.
// The producer test that handles a bare type parameter
// (`methodReturnsBareTypeParam`) looks for it among the METHOD's own type
// parameters, and a generic interface's member declares none — the parameter
// belongs to the ENCLOSING type. So the call was classified as a BORROW, the
// return site minted a second +1, and nobody discharged it.
//
// MEASURED on the base (r30-c1, 026624419), under ASan/LSan over 200
// iterations: "x!" on stdout, then
//
//     SUMMARY: AddressSanitizer: 7000 byte(s) leaked in 400 allocation(s).
//
// — the `x + tag` result string (6400 B in 200 objects) and its payload
// (600 B in 200 objects), one unreleased reference per call.
//
// THE RULE. §28: every heap object is disposed exactly once; §28.9: a
// runtime-managed value is reference-counted and its count is the number of
// owners. The caller of a bound member at a runtime-managed substitution owns
// exactly ONE reference, and the consumer TRANSFERS it — the same hand-off the
// non-generic-interface twin (`IB { method Get(s: string): string; }`) already
// gets, and the same hand-off a spelled `string` return gets.
//
// ORACLE. `runAotChecked` — the checked AOT oracle (generated-code
// AddressSanitizer + LeakSanitizer). The leak is INVISIBLE under the plain
// `runAot` oracle (a non-sanitized program leaks silently and exits 0), so a
// plain row would be GREEN on the base and would pin nothing.
//
// The rows are RED on the base: the sanitizer fires at exit, so the harness
// reports the leak as an error diagnostic. With the fix the program prints
// "x!", exits 0, and reports no leak.
//
// TWO SHAPES, ONE DEFECT. Row 1 is the issue's literal repro — the bound
// member call `e.Get("x")` with `where E: IGet<string>`, at a RECORD
// receiver (devirtualised to the record's own `Get`). Row 2 is the same
// defect reached through an INTERFACE-TYPED receiver (`e: IGet<string>`),
// where the itable dispatch runs the same delegated member: the base leaked
// 6965 B in 398 allocations there, and the fix closes both.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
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

// The issue's literal repro, verbatim (§14.2 / §28.9, v0.361).
const char* kIssueRepro =
    "module M; "
    "public interface IGet<T> "
    "  method Get(x: T): T; "
    "end IGet; "
    "public record R(tag: string): IGet<string> "
    "  public method Get(x: string): string "
    "    return x + tag; "
    "  end Get; "
    "end R; "
    "public class Prog "
    "  static method DS<E>(e: E): string where E: IGet<string> "
    "    return e.Get(\"x\"); "
    "  end DS; "
    "  public static method Main() "
    "    for var i in 0..<200 do "
    "      var r := new R(\"!\"); "
    "      var s := DS<R>(r); "
    "      if i = 199 then Console.WriteLine(s); end if; "
    "    end for; "
    "  end Main; "
    "end Prog; ";

// The same delegated member reached through an INTERFACE-TYPED receiver: the
// itable dispatch runs the record's own `Get` (§11.2), so the caller owns
// exactly one reference there too.
const char* kInterfaceTypedRepro =
    "module M; "
    "public interface IGet<T> "
    "  method Get(x: T): T; "
    "end IGet; "
    "public record R(tag: string): IGet<string> "
    "  public method Get(x: string): string "
    "    return x + tag; "
    "  end Get; "
    "end R; "
    "public class Prog "
    "  static method DS(e: IGet<string>): string "
    "    return e.Get(\"x\"); "
    "  end DS; "
    "  public static method Main() "
    "    for var i in 0..<200 do "
    "      var r := new R(\"!\"); "
    "      var s := DS(r); "
    "      if i = 199 then Console.WriteLine(s); end if; "
    "    end for; "
    "  end Main; "
    "end Prog; ";

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's literal repro: a `string` returned through a
// generic-interface bound `where E: IGet<string>` at a RECORD receiver.
//
// RED on the base (r30-c1): 200 iterations leaked 7000 B in 400 allocations
// (one unreleased reference per call); the sanitizer fired at exit, so the
// harness reported the leak as an error.
//
// GREEN with the fix: the bound call's single reference is TRANSFERRED by the
// generic body's `return` instead of a second +1 being minted on top of it;
// the program prints "x!", exits 0, and the sanitizer reports nothing.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_interface_bound_string_return_leak_10080,
           issue_repro_is_leak_free_and_prints_the_expected_value_spec_14_2) {
    JitResult r = runAotChecked(kIssueRepro);
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// ROW 2 — the same delegated member through an INTERFACE-TYPED receiver
// (`e: IGet<string>`), where the itable dispatch runs the same member.
//
// RED on the base (r30-c1): 200 iterations leaked 6965 B in 398 allocations —
// the same one unreleased reference per call, reached without a type-parameter
// bound.
//
// GREEN with the fix: the same single reference is transferred; the program
// prints "x!", exits 0, and the sanitizer reports nothing.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_interface_bound_string_return_leak_10080,
           interface_typed_receiver_is_leak_free_and_prints_the_expected_value_spec_11_2) {
    JitResult r = runAotChecked(kInterfaceTypedRepro);
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

