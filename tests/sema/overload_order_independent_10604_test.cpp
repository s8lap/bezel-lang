// §22.6 *Overloading* / §14.5 *Interaction with overloading* (v0.363) —
// #10604 fix-forward: the §22.6 resolution of an overload set that carries a
// LAMBDA-LITERAL argument must NOT depend on the DECLARATION ORDER of the
// candidates.
//
// THE RULES.
//   §22.6 (v0.363) *Resolution pipeline (road-map)*: "Resolving a call spans
//   several sections. The stages, in order … 2. Per-candidate type-argument
//   inference for generic candidates — §14.5. 3. Applicability over the
//   (substituted) signatures … 4. Exact-match ranking over the applicable
//   candidates … 5. The defaulted-arity tie-break … 6. The non-generic
//   preference, the last comparison … 7. Failing a unique winner: the
//   ambiguity error". The pipeline is a function of the candidates'
//   SUBSTITUTED SIGNATURES and the ARGUMENTS; it contains no
//   declaration-order rule anywhere.
//   §14.5 (v0.363) *Interaction with overloading*: "Inference is per candidate
//   and precedes applicability: each generic candidate infers against the call
//   independently; a candidate whose inference fails is inapplicable and drops
//   out (the call then resolves among the remaining candidates as usual)."
//   §14.5 (v0.363) phase 1 (*Inputs and phases*): "Each argument whose type is
//   self-determined — every non-function-typed argument, a function-typed
//   value, and a lambda's ANNOTATED parameter types — is unified structurally
//   against its parameter type". An UNANNOTATED lambda parameter is not
//   self-determined: it takes the type the CANDIDATE's (substituted) row
//   gives it (§27.4).
//   §14.5 (v0.363) phase 2 (*Function-typed arguments, left to right*): "For
//   each lambda-literal argument in argument order: the bindings established so
//   far are substituted into its parameter's function type; if every parameter
//   position of the lambda is then closed, the lambda's parameters take those
//   types (§27.4) and the body is typed (§27.3); the lambda's inferred return
//   type then unifies against the function type's return position, binding
//   type parameters still free."
//   §22.6 (v0.363) *Lambda-literal arguments*: "The lambda's parameters take
//   the candidate's (substituted) parameter types (§27.4) and the body is
//   typed (§27.3); the candidate is applicable at the position when the
//   lambda's inferred return type equals the candidate's return slot,
//   implicitly converts to it (§5.1), or binds it …; the candidate is exact at
//   the position when the inferred return type equals the return slot after
//   type-argument substitution, and converting otherwise."
//
// THE DEFECT (the review's F2).  The call-argument visitor — the pass that
// TYPES the call's lambda-literal arguments, which runs BEFORE the §22.6
// resolution because the resolution ranks by the arguments' types — read the
// callee as the FIRST same-name member, so the type it recorded for the
// lambda was ONE member's row and no other candidate's.  The resolution then
// read that recorded row for EVERY candidate, which NARROWED the candidate set
// to the member the visit happened to read first: the resolution was pinned to
// the first-declared candidate, and the answer depended on the DECLARATION
// ORDER — which §22.6's pipeline does not allow.  MEASURED on the round-0
// commit (`c0cb024c1`): 4 of the review's 12 order pairs disagreed, and the
// disagreement included a SILENTLY WRONG answer (`open:int` where §22.6
// requires `closed:long`) and a runtime crash (an unhandled
// `OverflowException` where §22.6 requires `closed:3000000000`).
//
// THE FIX.  The resolution judges a lambda-literal argument PER CANDIDATE —
// §14.5's phase 2 runs for each candidate with that candidate's substituted
// row, the lambda is typed at that row, and the position is graded by THAT
// row's inferred return type — so no candidate's verdict is read off another
// candidate's row, and §22.6's pipeline decides.  The house fixed this class
// once already (#6332: "`resolveMethodOverload` fell through to `return
// initial`, i.e. the first-declared candidate").
//
// THE ROWS.  Each row calls the SAME call in BOTH declaration orders — the
// generic candidate first and the closed candidate first — and requires the
// SAME answer.  A resolution that answered in declaration order passes one
// order and fails the other, so the PAIR is the test.
//
// EVERY row is RED on the base (`r30-c1`) — the generic-first order either
// SEGFAULTs (exit 139, empty stdout) or fails to compile ("Function return
// type does not match operand type of return inst!") — and EVERY row is also
// RED on the round-0 commit (`c0cb024c1`), whose resolution answered in
// DECLARATION ORDER on 14 of the review's 24 order pairs.
//
// The `string` rows use the closed candidate WITH a defaulted trailing
// parameter (`c4d`), not the matrix's plain `c4`: the plain `c4` shape is the
// one the round-0 commit already resolved correctly in BOTH orders (the two
// candidates' rows coincide, so narrowing the set did not change the answer),
// so a row over it would be GREEN on the round-0 and would not pin the
// fix-forward.  The `c4d` shape is the same `string` row with the review's
// `c6`-style defaulted parameter, and it IS order-dependent on the round-0
// (`open:a!?` with the generic first, `closed:a!?` with the closed first).
// The plain `c4` shape's measurement (base REFUSED with "`+` requires both
// operands to be `string`" — a NEW ACCEPTANCE, now `closed:a!?` in both
// orders) is in the commit body's BEHAVIOUR CHANGES list.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The two DECLARATION ORDERS of one shape, and the answer BOTH must give.
struct OrderPair {
    std::string genericFirst;
    std::string closedFirst;
    std::string expected;
};

// Build the two programs of one shape: the same two overload declarations and
// the same call, written in the two orders. `extraDecls` (when given) are
// members the CALL's body needs — they are appended AFTER both candidates, so
// the two programs hold the SAME member set and differ only in the order of
// the two candidates.
OrderPair orderPair(const std::string& genericDecl,
                    const std::string& closedDecl, const std::string& call,
                    const std::string& expected,
                    const std::string& extraDecls = std::string()) {
    auto program = [&](const std::string& decls) {
        return std::string("module M;\nimport System;\npublic class G\n") +
               decls + extraDecls + "end G;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    Console.WriteLine(" + call + ");\n"
               "    return 0;\n"
               "  end Main;\n"
               "end Program;\n";
    };
    OrderPair p;
    p.genericFirst = program(genericDecl + closedDecl);
    p.closedFirst = program(closedDecl + genericDecl);
    p.expected = expected;
    return p;
}

// The row: the same call in BOTH declaration orders, ONE expected answer.
void expectSameInBothOrders(const OrderPair& p) {
    for (const std::string& src : {p.genericFirst, p.closedFirst}) {
        JitResult r = runAot(src);
        BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, p.expected);
    }
}

// The GENERIC candidate of the review's matrix: `Fwd<T, R>(f: (T) -> R,
// g: (R) -> string, x: T)` — the shape of the issue's own repro.  It fills NO
// default.
const char* kGenericG1 =
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Fwd;\n";

// The same generic candidate with a DEFAULTED trailing parameter — the
// matrix's `g5` shape.  It fills ONE default, and §22.6's defaulted-arity
// tie-break ("a candidate applicable without filling any default is preferred
// over a candidate that fills one or more, provided the no-defaults candidate
// is better-or-equal at every supplied-argument position") applies BEFORE the
// non-generic preference.
const char* kGenericG5 =
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T, "
    "e: int := 0): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Fwd;\n";

// The CLOSED candidates of the review's matrix.
//
//   c1 — over `int`;          c2 — over `long`;      c3 — over `double`;
//   c4 — over `string` (the shape whose `string` variant is a NEW ACCEPTANCE);
//   c5 — the two function-typed parameters in the SWAPPED order, so the
//        generic candidate's second lambda does not type under its own row
//        and the generic candidate is INAPPLICABLE at that position (§22.6 —
//        "the candidate is applicable at the position when the lambda's
//        inferred return type equals the candidate's return slot, implicitly
//        converts to it … or binds it") and drops out;
//   c6 — with a DEFAULTED trailing parameter.
const char* kClosedC1 =
    "  public static method Fwd(f: (int) -> int, g: (int) -> string, x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";
const char* kClosedC2 =
    "  public static method Fwd(f: (long) -> long, g: (long) -> string, x: long): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";
const char* kClosedC3 =
    "  public static method Fwd(f: (double) -> double, g: (double) -> string, "
    "x: double): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";
// The `string` closed candidate WITH a defaulted trailing parameter — the
// `c4` row with the `c6`-style default.  See the header: the plain `c4` shape
// (no default) is GREEN on the round-0 commit, this one is not.
const char* kClosedC4D =
    "  public static method Fwd(f: (string) -> string, g: (string) -> string, "
    "x: string, e: int := 0): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";
const char* kClosedC5 =
    "  public static method Fwd(g: (int) -> string, f: (int) -> int, x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";
const char* kClosedC6 =
    "  public static method Fwd(f: (int) -> int, g: (int) -> string, x: int, "
    "e: int := 0): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";

// The review's matrix's CALLS — one per closed shape, and the CONVERSION
// VARIANT of each (the argument whose type reaches the closed candidate's
// parameter through a §5.1 conversion rather than identically).
struct CallPair {
    std::string exact;
    std::string conversion;
};

CallPair callsC1() {
    return CallPair{
        "G.Fwd(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3)",
        "G.Fwd(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3L)"};
}
CallPair callsC2() {
    return CallPair{
        "G.Fwd(lambda(v) => v * 10L, lambda(r) => (r + 1).ToString(), 3L)",
        "G.Fwd(lambda(v) => v * 10L, lambda(r) => (r + 1).ToString(), 3)"};
}
CallPair callsC3() {
    return CallPair{
        "G.Fwd(lambda(v) => v * 10.0, lambda(r) => (r + 1.0).ToString(), 3.0)",
        "G.Fwd(lambda(v) => v * 10.0, lambda(r) => (r + 1.0).ToString(), 3)"};
}
CallPair callsC4() {
    // The `string` shape has no conversion variant: a `string` argument
    // reaches a `string` parameter identically, and no §5.1 conversion
    // separates them.
    const std::string call =
        "G.Fwd(lambda(v) => v + \"!\", lambda(r) => r + \"?\", \"a\")";
    return CallPair{call, call};
}
CallPair callsC5() {
    return CallPair{
        "G.Fwd(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3)",
        "G.Fwd(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3L)"};
}
CallPair callsC6() {
    return CallPair{
        "G.Fwd(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3)",
        "G.Fwd(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3L)"};
}

// A shape of the review's matrix, with BOTH of its argument variants and
// BOTH declaration orders: four programs, ONE answer per variant.
struct MatrixShape {
    std::string generic;
    std::string closed;
    CallPair calls;
    std::string exactExpected;
    std::string conversionExpected;
};

// Run a shape's four programs: the two declaration orders of the exact call,
// and the two declaration orders of the conversion variant.
void expectShapeInBothOrders(const MatrixShape& s) {
    expectSameInBothOrders(orderPair(s.generic, s.closed, s.calls.exact,
                                     s.exactExpected));
    expectSameInBothOrders(orderPair(s.generic, s.closed, s.calls.conversion,
                                     s.conversionExpected));
}

MatrixShape shape(const char* generic, const char* closed, CallPair calls,
                  const char* exactExpected, const char* conversionExpected) {
    MatrixShape s;
    s.generic = generic;
    s.closed = closed;
    s.calls = std::move(calls);
    s.exactExpected = exactExpected;
    s.conversionExpected = conversionExpected;
    return s;
}

} // namespace

// §22.6 *Generic candidates* — the two candidates' SUBSTITUTED signatures
// coincide (`(int) -> int`, `(int) -> string`, `int`), so the tie reaches
// §22.6's last comparison and the NON-GENERIC candidate is selected: the
// program prints `closed:31`.
BEZEL_TEST(sema_overload_order_independent_10604,
           g1_c1_the_generic_beside_a_closed_int_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG1, kClosedC1, callsC1(),
                                  "closed:31\n", "open:31\n"));
}

// The `long` closed candidate: the two rows coincide, so the non-generic
// preference selects the closed overload (`closed:31`).
BEZEL_TEST(sema_overload_order_independent_10604,
           g1_c2_the_generic_beside_a_closed_long_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG1, kClosedC2, callsC2(),
                                  "closed:31\n", "open:31\n"));
}

// The `double` closed candidate: the two rows coincide, so the non-generic
// preference selects the closed overload (`closed:31`).
BEZEL_TEST(sema_overload_order_independent_10604,
           g1_c3_the_generic_beside_a_closed_double_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG1, kClosedC3, callsC3(),
                                  "closed:31\n", "open:31\n"));
}

// The `string` closed candidate WITH a defaulted trailing parameter: the two
// candidates' `string` rows coincide, so the type ranking ties, and §22.6's
// defaulted-arity tie-break ("a candidate applicable without filling any
// default is preferred over a candidate that fills one or more") applies
// BEFORE the non-generic preference — the GENERIC candidate fills NO default,
// so it wins, in BOTH declaration orders (`open:a!?`).
//
// The round-0 commit answered `open:a!?` with the generic declared first and
// `closed:a!?` with the closed one declared first — the declaration-order
// dependence this suite exists to pin.
BEZEL_TEST(sema_overload_order_independent_10604,
           g1_c4_the_generic_beside_a_closed_string_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG1, kClosedC4D, callsC4(),
                                  "open:a!?\n", "open:a!?\n"));
}

// The SWAPPED-PARAMETER closed candidate: the generic candidate's second
// lambda does not type under its OWN row, so the generic candidate is
// inapplicable at that position and DROPS OUT (§22.6 / §14.5) — the closed
// candidate wins, in BOTH declaration orders (`closed:31`).
BEZEL_TEST(sema_overload_order_independent_10604,
           g1_c5_the_swapped_parameter_overload_drops_the_generic_candidate_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG1, kClosedC5, callsC5(),
                                  "closed:31\n", "closed:31\n"));
}

// The closed candidate with a DEFAULTED trailing parameter: §22.6's
// defaulted-arity tie-break ("a candidate applicable without filling any
// default is preferred over a candidate that fills one or more, provided the
// no-defaults candidate is better-or-equal at every supplied-argument
// position") applies BEFORE the non-generic preference, so the GENERIC
// candidate wins — in BOTH declaration orders (`open:31`).
BEZEL_TEST(sema_overload_order_independent_10604,
           g1_c6_the_defaulted_arity_tie_break_picks_the_generic_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG1, kClosedC6, callsC6(),
                                  "open:31\n", "open:31\n"));
}

// The `g5` generic candidate (one defaulted trailing parameter) beside the
// closed `int` candidate (no default): the tie-break prefers the
// no-defaults candidate — the CLOSED one (`closed:31`).
BEZEL_TEST(sema_overload_order_independent_10604,
           g5_c1_the_no_default_candidate_wins_the_tie_break_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG5, kClosedC1, callsC1(),
                                  "closed:31\n", "open:31\n"));
}

// The `g5` generic candidate beside the closed `long` candidate.
BEZEL_TEST(sema_overload_order_independent_10604,
           g5_c2_the_generic_with_a_default_beside_a_closed_long_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG5, kClosedC2, callsC2(),
                                  "closed:31\n", "open:31\n"));
}

// The `g5` generic candidate beside the closed `double` candidate.
BEZEL_TEST(sema_overload_order_independent_10604,
           g5_c3_the_generic_with_a_default_beside_a_closed_double_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG5, kClosedC3, callsC3(),
                                  "closed:31\n", "open:31\n"));
}

// The `g5` generic candidate (ONE defaulted trailing parameter) beside the
// `string` closed candidate WITH a defaulted trailing parameter: BOTH fill a
// default, so §22.6's defaulted-arity tie-break does not separate them and
// §22.6's last comparison — the non-generic preference — selects the CLOSED
// candidate, in BOTH declaration orders (`closed:a!?`).
//
// The round-0 commit answered `open:a!?` with the generic declared first and
// `closed:a!?` with the closed one declared first.
BEZEL_TEST(sema_overload_order_independent_10604,
           g5_c4_the_generic_with_a_default_beside_a_closed_string_overload_resolves_the_same_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG5, kClosedC4D, callsC4(),
                                  "closed:a!?\n", "closed:a!?\n"));
}

// The `g5` generic candidate beside the SWAPPED-PARAMETER closed candidate:
// the generic candidate drops out (§22.6), the closed one wins.
BEZEL_TEST(sema_overload_order_independent_10604,
           g5_c5_the_swapped_parameter_overload_drops_the_generic_candidate_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG5, kClosedC5, callsC5(),
                                  "closed:31\n", "closed:31\n"));
}

// BOTH candidates fill a default: the defaulted-arity tie-break does not
// separate them, so §22.6's last comparison — the non-generic preference —
// selects the CLOSED candidate (`closed:31`).
BEZEL_TEST(sema_overload_order_independent_10604,
           g5_c6_both_fill_a_default_so_the_non_generic_preference_decides_in_both_orders_22_6) {
    expectShapeInBothOrders(shape(kGenericG5, kClosedC6, callsC6(),
                                  "closed:31\n", "open:31\n"));
}

// THE REVIEW'S ACCEPTANCE ROW — `w10` / `w11`: the same two overloads, the
// same call, differing only in which overload is DECLARED FIRST.
//
//   generic: Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T)
//   closed:  Fwd(f: (long) -> string, g: (string) -> string, x: int)
//
// §22.6 judges the lambda-literal argument PER CANDIDATE: under the generic
// candidate's substituted row (`(int) -> string`) the lambda's parameter is
// `int`, so `G.Over(int)` returns `string` — EXACT at the position; under the
// closed candidate's row (`(long) -> string`) the lambda's parameter is
// `long`, so `G.Over(long)` returns `string` — EXACT there too.  The two
// candidates TIE at every argument position, the defaulted-arity tie-break
// does not apply (neither fills a default), and §22.6's non-generic
// preference selects the CLOSED candidate: the program prints `closed:long`.
//
// The round-0 commit selected the GENERIC candidate in the generic-first
// order — a SILENTLY WRONG answer (`open:int`).
BEZEL_TEST(sema_overload_order_independent_10604,
           the_tie_at_every_position_goes_to_the_non_generic_candidate_in_both_orders_22_6) {
    const std::string generic =
        "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
        "    return \"open:\" + g(f(x));\n"
        "  end Fwd;\n";
    const std::string closed =
        "  public static method Fwd(f: (long) -> string, g: (string) -> string, x: int): string\n"
        "    return \"closed:\" + g(f(x));\n"
        "  end Fwd;\n";
    const std::string over =
        "  public static method Over(x: int): string\n"
        "    return \"int\";\n"
        "  end Over;\n"
        "  public static method Over(x: long): string\n"
        "    return \"long\";\n"
        "  end Over;\n";
    const std::string call =
        "G.Fwd(lambda(v) => G.Over(v), lambda(r) => r, 3)";
    expectSameInBothOrders(orderPair(generic, closed, call, "closed:long\n",
                                     over));
}

// THE REVIEW'S SECOND ACCEPTANCE ROW — `w07` / `w08`: the same two overloads
// with a body that OVERFLOWS under `int`.  Under the closed candidate's row
// the lambda's parameter is `long`, so the product does not overflow: the
// program prints `closed:3000000000`.  The round-0 commit selected the
// generic candidate in the generic-first order and the program died with an
// unhandled `OverflowException` (exit 70).
BEZEL_TEST(sema_overload_order_independent_10604,
           the_overflowing_body_runs_at_the_winner_s_row_in_both_orders_22_6) {
    const std::string generic =
        "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
        "    return \"open:\" + g(f(x));\n"
        "  end Fwd;\n";
    const std::string closed =
        "  public static method Fwd(f: (long) -> string, g: (string) -> string, x: int): string\n"
        "    return \"closed:\" + g(f(x));\n"
        "  end Fwd;\n";
    const std::string call =
        "G.Fwd(lambda(v) => (v * 1000000000).ToString(), lambda(r) => r, 3)";
    expectSameInBothOrders(orderPair(generic, closed, call,
                                     "closed:3000000000\n"));
}
