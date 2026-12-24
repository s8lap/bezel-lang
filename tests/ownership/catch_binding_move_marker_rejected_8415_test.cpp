// Spec-derived tests for issue #8415's ROUND-2 repair: the `move` MARKER on
// a catch-bound exception variable.
//
// THE RULES (v0.376):
//
//   * §31.1 (*Exception ownership*): "Inside a catch arm, the bound exception
//     variable (`var ex: Exception` in the arm pattern) is a borrow of the
//     in-flight exception; its source is the runtime, and its lifetime is the
//     arm body's." … "To preserve an exception past the arm body — for
//     logging, deferred reporting, or aggregation — copy the relevant data
//     out of it (typically `ex.Message`, `ex.StackTrace` — a `string`) into
//     separate owned values. Exception instances themselves cannot escape the
//     arm that caught them."
//   * §38.1 (*Move semantics for owned locals*): "Three spelling errors follow,
//     mirroring the call-site marker's rules: the marker on a borrow or
//     fresh-producer right-hand side; …" — with the worked example: "`var b
//     := owner;` // the aliasing idiom: a borrow; `owner` keeps the value" /
//     "`var c := move b;` // error: `b` is a borrow; there is nothing to
//     transfer".
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 9ccf7808e). The marker BYPASSED
// the borrow rules, so the SAME escape was refused or admitted by the SPELLING:
//
//   * `q := f;`   — REFUSED on the base, with the §31.1 escape diagnostic
//     "caught exception `f` may not be assigned to `q` — a caught exception is
//     a borrow whose lifetime is the catch arm body (the runtime disposes it
//     after the arm completes), and `q` lives in an enclosing block that
//     outlives the arm, so a later read would see a disposed exception";
//   * `q := move f;` — ADMITTED on the base. The marker made the read look
//     like a transfer, so the §31.1 escape check never saw it — and the
//     program then read a DISPOSED exception: a heap-use-after-free (the
//     runtime frees the instance when the arm completes).
//
// The other `move` spellings of a catch binding were already refused on the
// base, by the marker-economy rules: an `owned` argument
// ("a borrow cannot be passed where an `owned` value is required", §28.8), a
// plain argument ("the `move` call-site marker is only valid on an argument
// to an `owned` parameter", §22.3), an `owned`-field store and an `owned`
// return ("the `move` marker is redundant …", §28.3's marker economy).
//
// THE ROWS BELOW pin the two spellings that were admitted and are now
// refused: the marker on a catch binding in a LOCAL-BINDING position and in
// an ASSIGNMENT position. The controls that must NOT be refused — the plain
// borrow `var b := f;` inside the arm (a copy of the data out of the
// exception is what §31.1 prescribes) and the non-`move` escape `q := f;`
// (refused before this repair and still refused) — are GREEN on the base, so
// they are NOT gtest rows; they are in the lane's corpus-candidates directory
// with the spec sentence that decides them.
//
// THE ORACLE: the ownership pass, through `parseAndCheckOwnership` — the
// diagnostic under test is an ownership diagnostic.

#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::hasErrorMessage;
using bezel::test::parseAndCheckOwnership;

namespace {

// The catch binding moved into an OUTER local — the escape §31.1 forbids and
// the base's own §31.1 escape check refuses when the marker is absent.
std::string moveToOuterLocal() {
    return
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var q: Exception? := null; "
        "    try "
        "      throw new InvalidOperationException(\"boom\"); "
        "    catch "
        "      var f: Exception => do "
        "        q := move f; "
        "      end "
        "    end try; "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The catch binding moved into an ARM-LOCAL `using var` — the adopting
// position: the `using` disposes the value at the arm's end and the runtime
// disposes the in-flight exception after the arm completes, so the instance is
// released twice (a use-after-free / double dispose).
std::string moveIntoUsingVar() {
    return
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    try "
        "      throw new InvalidOperationException(\"boom\"); "
        "    catch "
        "      var f: Exception => do "
        "        using var e2 := move f; "
        "      end "
        "    end try; "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

}  // namespace

// §38.1's first spelling error — "the marker on a borrow or fresh-producer
// right-hand side" — applied to the catch binding, whose borrow §31.1
// declares: "`move` is not admitted on a borrow".
//
// RED on the base (r30-c1 @ 9ccf7808e): the program is ADMITTED, and the
// outer local then holds a reference to an exception the runtime has already
// disposed (a heap-use-after-free). GREEN with the repair.
BEZEL_TEST(catch_binding_move_marker_8415,
           move_marker_into_an_outer_local_rejected_spec_38_1_31_1) {
    auto r = parseAndCheckOwnership(moveToOuterLocal());
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(
        hasErrorMessage(r, "`move` is not admitted on a borrow"));
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, "is a caught exception"));
}

// The same rule in the adopting (`using var`) position.
BEZEL_TEST(catch_binding_move_marker_8415,
           move_marker_into_a_using_var_rejected_spec_38_1_31_1) {
    auto r = parseAndCheckOwnership(moveIntoUsingVar());
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(
        hasErrorMessage(r, "`move` is not admitted on a borrow"));
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, "is a caught exception"));
}
