// Codegen — #10062 / §14.2 *Interface conformance*, §11.2, §22.6 (v0.361).
//
// THE DEFECT. A member call resolved through a type-parameter bound
// (`where T: IA, IB`, `e.Get("x")` resolved by sema to `IB.Get(s: string)`)
// failed LLVM IR verification — or, for overloads that differ in arity,
// lowered to a degraded zero/null value — when the generic method was
// instantiated at a RECORD that declares two overloads of the member. A record
// receiver is a value, so the call is devirtualised to the record's own
// method (records are sealed, §9.6); that step picked the record's FIRST
// member of the bound method's NAME (`Get(n: int): int`), not the member that
// WITNESSES the bound's method, so the call was typed for the wrong overload.
//
// THE RULE. §11.2: the implementing member is the one whose signature matches
// the interface method's (same name, same parameter types); §22.6 ranks the
// overloads sema resolved the call to, and §14.2 requires the generic body's
// `e.M(...)` to run the same member a direct `r.M(...)` call would.
//
// THE VALUES. Every row asserts the program's EXACT stdout, the records carry
// a STRING field (a runtime-managed element) so the sanitizer leg has a
// refcount signal, and the calls run 200 times.
//
// ORACLE. `runAot`. Class receivers (itable dispatch) were already correct and
// live in the conformance corpus candidates, not here.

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

// The overloads differ by PARAMETER TYPE. The record holds a string.
const char* kTypeOverloads =
    "public interface IA  method Get(n: int): int;  end IA; "
    "public interface IB  method Get(s: string): string;  end IB; "
    "public record R(tag: string): IA, IB "
    "  public method Get(n: int): int return n + 1; end Get; "
    "  public method Get(s: string): string return s + tag; end Get; "
    "end R; ";

// The overloads differ by ARITY.
const char* kArityOverloads =
    "public interface IA  method Get(): int;  end IA; "
    "public interface IB  method Get(s: string): string;  end IB; "
    "public record R(tag: string): IA, IB "
    "  public method Get(): int return 42; end Get; "
    "  public method Get(s: string): string return s + tag; end Get; "
    "end R; ";

// `loops` iterations, printing the LAST result of each generic call.
std::string program(const std::string& decls, const std::string& bounds,
                    const std::string& calls, int loops) {
    return std::string("module M10062; ") + decls +
           "public class Prog "
           "  static method DB<T>(e: T): string where T: " + bounds +
           " return e.Get(\"x\"); end DB; "
           "  static method DA<T>(e: T): int where T: " + bounds +
           " return e." + calls + "; end DA; "
           "  public static method Main() "
           "    var b: string := \"\"; var a: int := 0; "
           "    for var i in 0..<" + std::to_string(loops) + " do "
           "      var r := new R(\"!\"); "
           "      b := DB<R>(r); a := DA<R>(r); "
           "    end for; "
           "    Console.WriteLine(b); Console.WriteLine(a); "
           "  end Main; "
           "end Prog;";
}

}  // namespace

// §14.2 / §11.2 / §22.6 (v0.361): `where T: IA, IB` at a record declaring
// `Get(n: int)` and `Get(s: string)`; `e.Get("x")` is `IB`'s overload.
// MEASURED pre-fix (r30-c1): "Function return type does not match operand
// type of return inst!" — IR verification failure.
BEZEL_TEST(constraint_bound_record_overload_10062, two_bounds_overloads_by_param_type_spec_14_2) {
    JitResult r = runAot(program(kTypeOverloads, "IA, IB", "Get(5)", 200));
    didNotCrash(r, 0, "x!\n6\n");
    assertNoLeak(r);
}

// The same record under the bounds in the OTHER order (the first bound owns
// the other overload).
BEZEL_TEST(constraint_bound_record_overload_10062, two_bounds_other_order_spec_14_2) {
    JitResult r = runAot(program(kTypeOverloads, "IB, IA", "Get(5)", 200));
    didNotCrash(r, 0, "x!\n6\n");
    assertNoLeak(r);
}

// ONE bound: `where T: IB` names only `IB.Get(s: string)`; the record still
// declares both overloads.
BEZEL_TEST(constraint_bound_record_overload_10062, single_bound_record_with_two_overloads_spec_11_2) {
    JitResult r = runAot(
        std::string("module M10062; ") + kTypeOverloads +
        "public class Prog "
        "  static method DB<T>(e: T): string where T: IB "
        "    return e.Get(\"x\"); end DB; "
        "  public static method Main() "
        "    var b: string := \"\"; "
        "    for var i in 0..<200 do "
        "      var r := new R(\"!\"); "
        "      b := DB<R>(r); "
        "    end for; "
        "    Console.WriteLine(b); "
        "  end Main; "
        "end Prog;");
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// Overloads that differ by ARITY: `Get()` from `IA`, `Get(s)` from `IB`.
// MEASURED pre-fix: the `IB` call was lowered to the degraded zero/null value
// (#2491 warning), printing an empty line.
BEZEL_TEST(constraint_bound_record_overload_10062, two_bounds_overloads_by_arity_spec_14_2) {
    JitResult r = runAot(program(kArityOverloads, "IA, IB", "Get()", 200));
    didNotCrash(r, 0, "x!\n42\n");
    assertNoLeak(r);
}
