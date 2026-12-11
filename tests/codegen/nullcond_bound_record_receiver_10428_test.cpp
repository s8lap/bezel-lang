// Codegen — #10428 / §14.2 *Type-parameter bounds*, §14.1, §9.2, §7.5, §26.5 (v0.361).
//
// THE DEFECT. A null-conditional BOUND call `e?.Get("q")` under
// `where E: IGet<string>` at a GENERIC RECORD `R<T>: IGet<T>` threw
// NullReferenceException at run time: the `?.` spelling does not go through
// the `.` spelling's dispatch, so three facts of the `.` spelling's receiver
// machinery were missing on it —
//   (a) the receiver's CONCRETE type under the active monomorphization
//       (§14.1), so the null test read the SEMANTIC type (`E?`, a bare type
//       parameter) instead of the record's tagged `{i8 hasValue; T}` carrier,
//       and the "fail-fast on non-pointer" guard DROPPED the whole `?.` call;
//   (b) the §9.2 devirtualisation of a bound interface member to a value
//       type's OWN member (`valueReceiverWitness`);
//   (c) the §9.2 / CG29 receiver shaping (a record member receives `this`
//       as a POINTER to the by-value receiver) and the value type's own type
//       parameters (the `.` spelling's #10253 arm).
// §7.5 ("`x?.M` returns null if `x` is null; otherwise it performs the
// access") and §26.5 (the member is resolved as `x.M` is) make the two
// spellings ONE access, so they may not disagree.
// The call lowered to NOTHING, the enclosing return degraded to a null behind
// the #2491 note, and `a!` raised NullReferenceException (exit 70) — while
// the CLASS receiver and the `.` spelling of the SAME member printed "q".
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

// The issue's literal repro: a null-conditional bound call at a generic
// RECORD receiver reached through a type parameter.
//
// MEASURED pre-fix (r30-c1): "Unhandled exception: System.NullReferenceException",
// exit 70, with the "internal: return-value expression failed to lower to a
// value (degraded to a zero/null return value) — #2491" note at the return.
BEZEL_TEST(nullcond_bound_record_receiver_10428,
           nullcond_bound_call_at_record_type_parameter_spec_14_2) {
    JitResult r = runAot(
        "module M; "
        "public interface IGet<T> method Get(x: T): T; end IGet; "
        "public record R<T>(tag: T): IGet<T> "
        "  public method Get(x: T): T return x; end Get; "
        "end R; "
        "public class Prog "
        "  static method DN<E>(e: E?): string? where E: IGet<string> "
        "    return e?.Get(\"q\"); end DN; "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      var r := new R<string>(\"!\"); "
        "      if i = 199 then "
        "        var a := DN<R<string>>(r); "
        "        Console.WriteLine(a!); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    didNotCrash(r, 0, "q\n");
    assertNoLeak(r);
}

// The same access spelled on a DIRECTLY-typed nullable record receiver: the
// `?.` spelling must read the member at the value type itself (§26.5) and
// pass `this` as the address of the by-value receiver (§9.2 / CG29).
//
// MEASURED pre-fix (r30-c1): "Basic Block in function 'Prog$DN' does not have
// terminator! label %nullcall.end" — IR verification failure.
BEZEL_TEST(nullcond_bound_record_receiver_10428,
           nullcond_call_at_nullable_record_receiver_spec_26_5) {
    JitResult r = runAot(
        "module M; "
        "public interface IGet<T> method Get(x: T): T; end IGet; "
        "public record R<T>(tag: T): IGet<T> "
        "  public method Get(x: T): T return x; end Get; "
        "end R; "
        "public class Prog "
        "  static method DN(r: R<string>?): string? "
        "    return r?.Get(\"q\"); end DN; "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      var r := new R<string>(\"!\"); "
        "      if i = 199 then "
        "        var a := DN(r); "
        "        Console.WriteLine(a!); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    didNotCrash(r, 0, "q\n");
    assertNoLeak(r);
}
