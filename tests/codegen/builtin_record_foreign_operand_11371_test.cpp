// Spec-derived regression test for issue #11371 — a BUILT-IN RECORD compared
// with an operand of a DIFFERENT type crashed the compiler, emitted malformed
// IR, or answered differently from the equivalent USER record.
//
// THE SPEC.
//
// Language spec §8.4 ("`=` and `<>`"), verbatim:
//
//     "`a = b` invokes `a.Equals(b)`, with a null-safe wrapper: `null = null`
//      is `true`; `null = nonNull` and `nonNull = null` are `false`. `<>` is
//      the negation. The wrapper belongs to the equality operators, not to
//      `Equals`: over a nullable operand, `a = b` and `a <> b` decide the
//      absent cases first, as above, and only when both operands are present
//      dispatch to the overloaded operator where one is declared
//      ([§25.2](#sec-operator-overloading-restrictions)), or to `Equals`
//      otherwise."
//
// Language spec §8.3 ("`Equals` and `GetHashCode`"), verbatim:
//
//     "Through the slot an argument that is not a `C`, `null` included,
//      compares unequal without the body running, so a `C?`- or
//      `Object?`-typed argument reaches the member the same way."
//
// Language spec §9.2 ("Body records"), verbatim:
//
//     "Through the slot — a boxed receiver, or `Object`'s surface reached with
//      an argument that is not a `T`, `null` included — the member runs only
//      on a `T` payload and any other argument compares unequal without the
//      body running."
//
// Language spec §9.1 ("Positional records"): a positional record's value
// equality is "based on all positional fields".
//
// Language spec §31.4: "`public record ExceptionInfo(TypeName: string, Message:
// string, StackTrace: string);`" — a RECORD the compiler models without a
// user declaration.
//
// ⇒ A built-in record is a record: `ExceptionInfo = b` invokes
// `ExceptionInfo.Equals(b)`, which through the Object slot answers
// "unequal without the body running" for an argument that is not an
// `ExceptionInfo` — EXACTLY as the equivalent user record answers. `<>` is
// the negation, and a nullable operand is decided by §8.4's null-safe
// wrapper BEFORE the comparison.
//
// THE DEFECT (issue #11371, MEASURED on staging r30-c1 / e06360f11).
//
//   * `ExceptionInfo = int?`  → the compiler SEGFAULTED (a core dump);
//   * `ExceptionInfo = int`   → the compiler emitted MALFORMED IR ("Both
//     operands to ICmp instruction are not of the same type!") and the build
//     ended with "codegen error: IR verification failed";
//   * `ExceptionInfo = string?` → the same malformed IR;
//   * `ExceptionInfo = ExceptionInfo?` → the same malformed IR;
//   * `Point = int?` and `Point = Point?` (the USER record's own pairs) → the
//     same malformed IR;
//   * `ExceptionInfo = o` where `o: Object` holds an equal `ExceptionInfo` →
//     `False`, while the equivalent user record answered `True`.
//   * `o as ExceptionInfo` → the cast DEGRADED (#2434's "the initializer
//     expression failed to lower to a value" warning) and the program printed
//     `False`, where §17.4 requires `True` (the result of `as` is always
//     nullable, so the answer is `true` for a present value);
//
// THE FIX.
//
//   * The record's foreign-operand comparison answers through §8.4's rules in
//     ONE place — the null-safe wrapper for a nullable operand of the SAME
//     record type (§8.4), and the Object slot's "unequal without the body
//     running" for every other foreign operand (§8.3 / §9.2) — so the
//     built-in record and the user record answer alike, and `<>` is the
//     negation of `=`.
//   * A built-in record BOXES into `Object` (§8.6) like a user record: it had
//     no box vtable at all, so the boxing was a silent no-op, the record's raw
//     struct bytes landed in an `Object` slot, and every `Object` operation on
//     it read garbage.
//   * The `as` cast to a built-in record produces the tagged {hasValue,
//     payload} carrier §7.2 gives the nullable form of a value type — the
//     same shape the Range (#10794) and choice (#10793) targets get — so the
//     comparison reads the hasValue tag and not the payload's first word.
//
// Cite: §8.4, §8.3, §8.6, §9.1, §9.2, §17.4, §31.4, v0.376; §12.7, v0.377.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <vector>

#include "driver/Driver.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The user record the rows compare against — the CONTROL the issue names
// ("compare with a user record boxed the same way"). It has the same SHAPE
// as `ExceptionInfo` (§31.4): two `int` properties.
const char* kPointDecl =
    "public record Point\n"
    "  public readonly property X: int;\n"
    "  public readonly property Y: int;\n"
    "  public constructor(x: int, y: int)\n"
    "    X := x;\n"
    "    Y := y;\n"
    "  end constructor;\n"
    "end Point;\n";

// A program whose body is `body`; the driver prints each line.
std::string program(const std::string& body,
                    const std::string& decls = std::string()) {
    return
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        + decls +
        "public class Program\n"
        "  public static method Main(): int\n"
        + body +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The row's oracle: the program must COMPILE, RUN to completion, print
// EXACTLY `expected` (one line per printed line) and exit 0.
//
// `runAot` fills `diagnostics` only on a REJECT, so a row that asserts on
// the output is not vacuous on a program that compiles: the expected text is
// read off the program's own stdout, and it is compared EXACTLY — a stray
// extra line (a duplicated value, a count that did not change) fails the
// row, where a substring test would not.
void expectOutput(const std::string& body,
                  std::initializer_list<const char*> expected,
                  const std::string& decls = std::string()) {
    JitResult r = runAot(program(body, decls));
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string want;
    for (const char* e : expected) {
        if (!want.empty()) want += "\n";
        want += e;
    }
    BEZEL_EXPECT_EQ(r.stdoutText, want + "\n");
}

}  // namespace

// ── §8.4 / §8.3 / §9.2: the built-in record answers as a record does ──────
//
// A foreign operand is boxed (§8.6) and reaches the record's `Equals`
// through the Object slot, where "an argument that is not a `C` … compares
// unequal without the body running" (§8.3) — so the answer is `False`, in
// BOTH operand orders, and for the USER record's own pair alike.
//
// BOUNDARY CONTROL: green on the base (the base answered `False` too), and
// red under a plausible wrong fix — one that folded the pair to `True`.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           foreign_int_operand_compares_unequal_in_both_orders) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: int := 3;\n"
        "    var o2: int := 3;\n"
        "    Console.WriteLine(r = o);\n"
        "    Console.WriteLine(o = r);\n"
        "    Console.WriteLine(p = o2);\n"
        "    Console.WriteLine(o2 = p);\n",
        {"False", "False", "False", "False"}, kPointDecl);
}

// `<>` is the negation of `=` (§8.4).
//
// BOUNDARY CONTROL: green on the base, and red under a plausible wrong fix —
// one that forgot the negation on the foreign-operand arm.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           foreign_int_operand_compares_unequal_with_the_inequality_operator) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: int := 3;\n"
        "    var o2: int := 3;\n"
        "    Console.WriteLine(r <> o);\n"
        "    Console.WriteLine(o <> r);\n"
        "    Console.WriteLine(p <> o2);\n"
        "    Console.WriteLine(o2 <> p);\n",
        {"True", "True", "True", "True"}, kPointDecl);
}

// A NULLABLE-VALUE operand (`int?`) is the pair the base CRASHED on (the
// built-in record) or emitted malformed IR for (the user record). §8.4's
// null-safe wrapper decides the absent case first; a PRESENT operand is
// boxed (§8.6) and is not a `C`, so the answer is `False` either way.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           nullable_int_operand_compares_unequal) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: int? := 3;\n"
        "    var o2: int? := 3;\n"
        "    Console.WriteLine(r = o);\n"
        "    Console.WriteLine(o = r);\n"
        "    Console.WriteLine(p = o2);\n"
        "    Console.WriteLine(o2 = p);\n",
        {"False", "False", "False", "False"}, kPointDecl);
}

// The same pair with the nullable operand ABSENT: §8.4's wrapper — "`null =
// nonNull` and `nonNull = null` are `false`".
BEZEL_TEST(builtin_record_foreign_operand_11371,
           absent_nullable_int_operand_compares_unequal) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: int? := null;\n"
        "    var o2: int? := null;\n"
        "    Console.WriteLine(r = o);\n"
        "    Console.WriteLine(o = r);\n"
        "    Console.WriteLine(p = o2);\n"
        "    Console.WriteLine(o2 = p);\n",
        {"False", "False", "False", "False"}, kPointDecl);
}

// A nullable REFERENCE operand (`string?`) is the pair the base emitted
// malformed IR for.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           nullable_string_operand_compares_unequal) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: string? := null;\n"
        "    var o2: string? := null;\n"
        "    Console.WriteLine(r = o);\n"
        "    Console.WriteLine(o = r);\n"
        "    Console.WriteLine(p = o2);\n"
        "    Console.WriteLine(o2 = p);\n",
        {"False", "False", "False", "False"}, kPointDecl);
}

// A NULLABLE RECORD operand against a FOREIGN nullable operand — the pair
// the base CRASHED on for the built-in record (the compiler SEGFAULTED: the
// payload comparison read the scalar operand as the record's first slot).
//
// §8.4's null-safe wrapper decides the ABSENT cases first — "`null = null`
// is `true`" — and only when both operands are PRESENT does the pair reach
// the record's `Equals`, which through the Object slot answers "unequal
// without the body running" for an argument that is not a `C` (§8.3 / §9.2).
// The USER record's own pair answers the same way.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           nullable_record_against_a_foreign_nullable_operand) {
    expectOutput(
        "    var a: ExceptionInfo? := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var b: ExceptionInfo? := null;\n"
        "    var p: Point? := new Point(0, 0);\n"
        "    var q: Point? := null;\n"
        "    var o: int? := 3;\n"
        "    var n: int? := null;\n"
        "    Console.WriteLine(a = o);\n"
        "    Console.WriteLine(p = o);\n"
        "    Console.WriteLine(a = n);\n"
        "    Console.WriteLine(p = n);\n"
        "    Console.WriteLine(b = n);\n"
        "    Console.WriteLine(q = n);\n",
        {"False", "False", "False", "False", "True", "True"}, kPointDecl);
}

// §12.7 (v0.377) / §8.6 (v0.376): the built-in record BOXES into `Object`
// (§8.6) like a user record, so the box carries the record's own RUNTIME
// TYPE IDENTITY — the identity a §12.7 type test consults ("its runtime type
// is its static type (§8.2)"), and §8.2's "runtime type identity is fixed at
// allocation and cannot be overridden" (§2.8.3 rule 4: one type at runtime).
// A built-in record had no box at all, so the test found no identity and was
// dropped.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           object_operand_carries_the_builtin_records_type_tag) {
    expectOutput(
        "    var e: Object := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p: Object := new Point(0, 0);\n"
        "    Console.WriteLine(e is ExceptionInfo);\n"
        "    Console.WriteLine(p is Point);\n"
        "    Console.WriteLine(e is Point);\n",
        {"True", "True", "False"}, kPointDecl);
}

// §8.6: a built-in record BOXES into `Object` like a user record, so an
// `Object` operand may HOLD an equal record — and then §8.3's slot runs the
// member on the `T` payload (§9.2) and the answer is the record's own value
// equality. An `Object` holding anything else is not a `C`, so it compares
// unequal (§8.3).
BEZEL_TEST(builtin_record_foreign_operand_11371,
           object_operand_holding_an_equal_record_compares_equal) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: Object := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var o2: Object := new Point(0, 0);\n"
        "    var o3: Object := new ExceptionInfo(\"X\", \"Y\", \"Z\");\n"
        "    var o4: Object := 3;\n"
        "    Console.WriteLine(r = o);\n"
        "    Console.WriteLine(p = o2);\n"
        "    Console.WriteLine(r = o3);\n"
        "    Console.WriteLine(p = o4);\n",
        {"True", "True", "False", "False"}, kPointDecl);
}

// The same pair in the OTHER operand order (§8.4 makes the LEFT operand the
// receiver, so the boxed side swaps).
BEZEL_TEST(builtin_record_foreign_operand_11371,
           object_operand_holding_an_equal_record_compares_equal_in_the_other_order) {
    expectOutput(
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var p := new Point(0, 0);\n"
        "    var o: Object := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var o2: Object := new Point(0, 0);\n"
        "    Console.WriteLine(o = r);\n"
        "    Console.WriteLine(o2 = p);\n",
        {"True", "True"}, kPointDecl);
}

// §17.4 / §8.6 / §7.2: `o as T` for a VALUE-type target UNBOXES — "The
// result type of `as` is always nullable, independent of whether the target is
// a value or reference type", so the result is `T?`, the tagged
// {hasValue, payload} carrier §7.2 gives the nullable form of a value type.
// A built-in record boxes (§8.6) like a user record, so the cast must produce
// that carrier.
//
// MEASURED (issue #11371): on the base the cast DEGRADED (#2434's "the
// initializer expression failed to lower to a value" warning) and the program
// printed `False` where §17.4 requires `True`; on a build that boxed the
// record but not the carrier, the `<> null` test read the payload's FIRST
// WORD (a string pointer) as the i8 hasValue tag and the compiler emitted
// MALFORMED IR ("Both operands to ICmp instruction are not of the same
// type!") and the build died with "codegen error: IR verification failed".
//
// The failed cast is §8.6's "Unboxing reverses the process": a box that holds
// something else is not a `T`, so the result is `null`.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           as_cast_to_a_builtin_record_produces_the_nullable_carrier) {
    expectOutput(
        "    var o: Object := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var a := o as ExceptionInfo;\n"
        "    Console.WriteLine(a <> null);\n"
        "    Console.WriteLine(a!.Message);\n"
        "    var b := o as ExceptionInfo?;\n"
        "    Console.WriteLine(b <> null);\n"
        "    var c: Object := 3;\n"
        "    var d := c as ExceptionInfo;\n"
        "    Console.WriteLine(d <> null);\n",
        {"True", "M", "True", "False"}, kPointDecl);
}

// Inside a GENERIC body the pair compares at the instantiation (§14.1) —
// the template body is lowered too, so the answer must hold in both.
BEZEL_TEST(builtin_record_foreign_operand_11371,
           nullable_int_operand_compares_unequal_inside_a_generic_body) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public record Point\n"
        "  public readonly property X: int;\n"
        "  public readonly property Y: int;\n"
        "  public constructor(x: int, y: int)\n"
        "    X := x;\n"
        "    Y := y;\n"
        "  end constructor;\n"
        "end Point;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Program.Cmp<int>(3));\n"
        "    Console.WriteLine(Program.Cmp<int>(3));\n"
        "    return 0;\n"
        "  end Main;\n"
        "  public static method Cmp<T>(o: int?): bool\n"
        "    var r := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    return r = o;\n"
        "  end Cmp;\n"
        "end Program;\n";
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nFalse\n"));
}
