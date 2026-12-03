// Sema — §22.5 / §14.5 / §15.4 / §5.1 / #10048: a collection-literal
// argument that a REORDERED named argument binds to a formal is checked
// against that formal's SUBSTITUTED parameter type — the same verdict the
// in-order spelling of the very same call gets.
//
// THE RULE.
//
// §22.5 (v0.361), *Optional parameters and named arguments*: "Named
// arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound
// by at most one supplied argument."
//
// §14.5 (v0.361), *Inputs and phases*: "Inference runs after arity filtering
// and named-argument binding (§22.5) fix the argument-to-parameter
// correspondence; omitted optional parameters contribute nothing." Phase 1
// (argument-driven unification): "neither is a collection literal argument,
// which has no standalone type (§15.4), and like `null` it contributes no
// binding" — so the literal contributes NO binding and `T` comes from the
// other argument alone.
//
// §15.4 (v0.361), *Collection literals*: "A collection literal has no
// standalone type. It is well-typed only in a context that provides the
// target type: a type annotation, or the parameter type of a method call."
// The target type here is the SUBSTITUTED `Array<int>`, and §5.1 makes the
// `bool` element the rejection.
//
// THE DEFECT (#10048, MEASURED on the base r30-c1 @ ee9612b91).
// `ExprTC::typeCall`'s §15.4 collection-literal element check (the block
// #8625 added, src/sema/ExprTypecheck_Calls.cpp) walked the call's
// arguments and the callee's formals TOGETHER BY INDEX — `ce.args[pi].value`
// against `md->params[pi]` — so it judged the literal against the formal
// at the literal's WRITTEN index, not against the formal §22.5 binds it to.
//
// MEASURED on the base:
//
//   `G.Take(b := true, first := 1, xs := [true])`   ACCEPTED
//   `G.Take(xs := [true], first := 1, b := true)`   rejected (§5.1)
//   `G.Take([true], 1, true)`                       rejected (§5.1)
//
// The first is the SAME call as the second (§22.5 binds `xs := [true]` to
// the formal `xs` either way), so the two spellings must get the same
// verdict. The accepted one is not merely unchecked: `T` is bound to `int`
// by `first := 1`, the `bool` element is built into an `Array<int>`, and
// under ASan the program dies with a stack-buffer-overflow in
// `bz_array_add` (the runtime copies 4 bytes out of the 1-byte `bool`
// element slot).
//
// THE FIX. The check iterates the §22.5 CORRESPONDENCE — the argument bound
// to each PARAMETER — and not the argument's written position, the same
// binder (`bindArgsToParams`) and the same `callBinding` map #9328,
// #10060 and #10061 already read.
//
// ⚠ Every row is RED on the base. The in-order named spelling, the
// all-positional spelling and the correctly-typed reordered spelling are
// green on the base and travel as conformance-corpus candidates (lane
// contract §7), not as rows.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The callee: a generic method whose FIRST formal is the `Array<T>` one,
// and a sibling whose formal ORDER puts the `bool` first — so the literal's
// written index and the formal's index differ in two different ways.
const char* kCallee =
    "module M; "
    "import System; "
    "public class G "
    "  public static method Take<T>(xs: Array<T>, first: T, b: bool): int "
    "    Console.WriteLine(xs[0].ToString()); "
    "    return xs.Count; "
    "  end Take; "
    "  public static method Take2<T>(b: bool, xs: Array<T>, first: T): int "
    "    Console.WriteLine(xs[0].ToString()); "
    "    return xs.Count; "
    "  end Take2; "
    "end G; "
    "public class Program ";

std::string program(const std::string& mainBody) {
    return std::string(kCallee) +
           "  public static method Main(): int " + mainBody +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// Every diagnostic the harness produced, concatenated — the sanitizer
// report the ASan leg embeds in the diagnostic text when it fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The §15.4 element check's own diagnostic, against the SUBSTITUTED
// parameter type: the `bool` element is not implicitly convertible to the
// `int` the `Array<int>` target carries.
bool hasElementDiag(const JitResult& r) {
    return diagnosticMessageContains(
               r,
               "the collection-literal element has a type that is not "
               "implicitly convertible to the target type (§5.1)") &&
           diagnosticMessageContains(
               r, "between integers and `bool` is never implicit");
}

}  // namespace

// ROW 1 — the issue's own repro: the literal is written LAST but binds the
// FIRST formal. Base: ACCEPTED (and the `bool` element is built into an
// `Array<int>` — an ASan stack-buffer-overflow in `bz_array_add`).
// Fixed: rejected by the §5.1 element check, at the literal's own site.
BEZEL_TEST(sema_named_arg_reordered_collection_literal_element_10048,
           issue_repro_literal_written_last_binds_the_first_formal) {
    auto r = runAot(program(
        "    var n: int := G.Take(b := true, first := 1, xs := [true]); "
        "    Console.WriteLine(n.ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasElementDiag(r));
    // The program never reached codegen, so the sanitizer never saw a run:
    // on the base arm this text carries the `bz_array_add` overflow.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ROW 2 — a THREE-argument permutation in which the literal is written
// FIRST and binds the SECOND formal (the callee's formal order is
// permuted too, so the literal's written index and the formal's index
// differ in the other direction). Base: ACCEPTED. Fixed: the same §5.1
// element rejection.
BEZEL_TEST(sema_named_arg_reordered_collection_literal_element_10048,
           three_argument_permutation_literal_written_first_binds_the_second) {
    auto r = runAot(program(
        "    var n: int := G.Take2(xs := [true], b := true, first := 1); "
        "    Console.WriteLine(n.ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasElementDiag(r));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}
