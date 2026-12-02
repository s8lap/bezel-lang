// Regression tests for issue #10094 — a lambda's RETURNED VALUE was not
// checked against the target function type's return slot in three positions:
// a typed local's initializer, a NESTED lambda's return, and an
// EXPLICIT-type-argument call's argument.
//
// THE DEFECT. §27.3 (v0.361) types a lambda's body against the target
// function type's return slot, and §5.1's implicit reference conversions are
// a CLOSED list — identity, class to base class, any type to `Object`, a type
// to an interface it implements or conforms to, interface to extended
// interface, "a type parameter to an interface or class its constraints
// guarantee conformance to" (§14.2), and §12.9's variance-induced conversions.
// TWO type parameters of the same declaration are NONE of those rows (the
// identity row covers a type parameter only at itself), and §3.6 rule 2 checks
// a generic body once, under the weakest assumption its constraints establish.
//
// #10085 fixed the same class for a lambda at the enclosing method's declared
// `() -> U` and for a `=> [..]` collection-literal element, and disclosed the
// typed-local residual. #10094 closes the three positions that were still
// open. MEASURED on the base (`r30-c1` @ e47324105):
//
//   A  `var f: () -> U := lambda() => t;`      ACCEPTED (no diagnostic at all)
//   B  `() -> () -> U` at a `T`-typed value     ACCEPTED (no diagnostic at all)
//   C  `() -> () -> string` at an `int`        codegen: "Function return type
//                                               does not match operand type of
//                                               return inst!" (IR verifier)
//   D  `App<string>(lambda() => t)`            the same IR-verifier abort
//
// ORACLE. Every reject row asserts rejection AND the diagnostic's own wording
// AND its COUNT and line:column — the pre-fix failure for two of the four was
// itself a compile failure (the IR-verifier abort), so a bare `!ran` would
// pass on both arms. The one control row RUNS and asserts the exact stdout,
// the exit code and a clean sanitizer leg.
//
// Cite: spec §5.1, §14.2 *Type-parameter bounds*, §3.6 rule 2, §27.3, v0.361.

#include "support/aot_support.hpp"  // runAot, runAotChecked
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <cstdint>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program is rejected with EXACTLY ONE diagnostic, carrying `needle`, at
// `lineCol`.
//
// The AOT harness packs the driver's whole stderr into ONE `Diagnostic` at
// `SourceLocation{}` (see support/aot_support.hpp), so each real diagnostic's
// `<path>:<line>:<col>: ` prefix lives in the MESSAGE TEXT — it is parsed
// there, one output line at a time.
void expectOneDiagnostic(const std::string& program, const std::string& needle,
                          const char* lineCol) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    std::size_t n = 0;
    std::size_t located = 0;
    std::string where;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string text;
        while (std::getline(in, text)) {
            std::smatch m;
            if (!std::regex_match(text, m, kLoc)) continue;
            ++located;
            if (m[3].str().find(needle) == std::string::npos) continue;
            if (n++ == 0) where = m[1].str() + ":" + m[2].str();
        }
    }
    // ONE diagnostic, and it is the one the needle names.
    BEZEL_EXPECT_EQ(n, std::size_t(1));
    BEZEL_EXPECT_EQ(located, std::size_t(1));
    BEZEL_EXPECT_EQ(where, std::string(lineCol));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const bezel::test::JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

// #8808's own wording for the type-parameter pair — unique in src/.
const char kTypeParamNotConvertible[] =
    "the type parameter `T` is not implicitly convertible to the type "
    "parameter `U`";
// #10085's wording for the same check — the §5.1 sentence the arm appends its
// reason to.
const char kNotConvertible[] =
    "the lambda body's returned value has a type that is not implicitly "
    "convertible to the target type (§5.1)";

}  // namespace

// ── A — a TYPED LOCAL's initializer ─────────────────────────────────────────
// `var f: () -> U := lambda() => t;` — the local's DECLARED type is a type
// written in the enclosing scope, so `U` is a real target (§5.1 has no `T` to
// `U` row) and the lambda's returned value must satisfy it. Pre-fix: the
// program compiled with NO diagnostic.
BEZEL_TEST(lambda_returned_value_target_10094,
           typed_local_initializer_rejected_spec_5_1) {
    expectOneDiagnostic(
        R"BZ(module M;
public class Program
  public static method A<T, U>(t: T)
    var f: () -> U := lambda() => t;
  end A;
  public static method Main() end Main;
end Program;
)BZ",
        kTypeParamNotConvertible, "4:35");
}

// ── B — a NESTED lambda's returned value, against a type parameter ──────────
// `() -> () -> U` — the INNER lambda is the outer lambda's returned value, so
// the inner lambda's own returned value must satisfy `U` (§27.3 types a
// lambda's body against the target function type's return). Pre-fix: the
// program compiled with NO diagnostic.
BEZEL_TEST(lambda_returned_value_target_10094,
           nested_lambda_generic_return_rejected_spec_5_1) {
    expectOneDiagnostic(
        R"BZ(module M;
public class Program
  public static method B<T, U>(t: T): () -> () -> U => lambda() => lambda() => t;
  public static method Main() end Main;
end Program;
)BZ",
        kTypeParamNotConvertible, "3:80");
}

// ── C — a NESTED lambda's returned value, against a CONCRETE type ───────────
// `() -> () -> string` at an `int` — the same position with a concrete inner
// type. Pre-fix: the program reached codegen and aborted the IR verifier
// ("Function return type does not match operand type of return inst!").
BEZEL_TEST(lambda_returned_value_target_10094,
           nested_lambda_concrete_return_rejected_spec_5_1) {
    expectOneDiagnostic(
        R"BZ(module M;
public class Program
  public static method C(t: int): () -> () -> string => lambda() => lambda() => t;
  public static method Main() end Main;
end Program;
)BZ",
        kNotConvertible, "3:81");
}

// ── D — an EXPLICIT-type-argument call's argument ──────────────────────────
// `App<string>(lambda() => t)` — the call's explicit type argument BOUNDS the
// callee's own type parameter at this call site (§14.5), so the formal the
// lambda is checked against is the SUBSTITUTED one (`() -> string`). Pre-fix:
// the same IR-verifier abort as C. (The member-access spelling of the same
// call, `Program.App<string>(…)`, was already rejected: the explicit list was
// read only from that callee form.)
BEZEL_TEST(lambda_returned_value_target_10094,
           explicit_type_argument_call_rejected_spec_5_1) {
    expectOneDiagnostic(
        R"BZ(module M;
public class Program
  public static method App<V>(f: () -> V): V => f();
  public static method D(t: int): string => App<string>(lambda() => t);
  public static method Main() end Main;
end Program;
)BZ",
        kNotConvertible, "4:69");
}

// ═════════ BOUNDARY CONTROL ═════════════════════════════════════════════════
// §14.2 *Type-parameter bounds*: `where T: U` gives the clause SUBTYPE
// semantics, so a `T`-typed value IS a `U`-typed value INSIDE the body — the
// one relation §5.1's type-parameter row admits between two type parameters.
// The instantiation `A<Dog, Animal>` satisfies the clause (`Dog` is derived
// from `Animal`, §12), so the constraint holds there.
//
// This control is RED under a plausible wrong fix: a fix that rejects every
// two-type-parameter pair (i.e. one that ignores the `where` chain) makes this
// program fail to compile, so the row fails. The 200× loop exercises the
// conversion under the sanitizer; the program is a RUNNING one (it prints),
// so its stdout and exit code are asserted too.
//
// The other admitting twins — `T` at `T` (§5.1's identity row), the inferred
// call `App(lambda() => t)` (the callee's type parameter is an INFERENCE slot
// there, §14.5 phase 1), the nested lambdas with matching types, and the
// `null` return at `() -> T?` (§5.1's "Nullable conversions") — are
// spec-decided and live in the lane's `corpus-candidates/` directory, not here
// (lane contract §7).
BEZEL_TEST(lambda_returned_value_target_10094,
           where_bound_typed_local_admitting_twin_runs_200x_control) {
    auto r = runAotChecked(
        R"BZ(module M;
public class Animal
end Animal;
public class Dog: Animal
end Dog;
public class Program
  public static method A<T, U>(t: T): int where T: U
    var f: () -> U := lambda() => t;
    Console.WriteLine("ok");
    return 1;
  end A;
  public static method Main()
    for var i in 0..<200 do
      _ := Program.A<Dog, Animal>(new Dog());
    end for;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}
