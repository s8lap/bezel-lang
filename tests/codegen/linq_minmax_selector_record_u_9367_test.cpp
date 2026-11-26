// Regression tests for issue #9367 — the SELECTOR `Min`/`Max` whose result type
// `U` is a USER RECORD.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5 (v0.360) declares the selector form as
//         public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//         public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//     ⇒ `U` is the SELECTOR's RETURN TYPE — here the RECORD itself — and the
//     ORDER is that type's own `IComparable<U>.CompareTo`.
//   * stdlib §2.8 (v0.360) declares `IComparable<T>`, and its comparison
//     fixes what the ORDER means: "`a.CompareTo(b)` returns a negative number
//     if `a < b`, zero if equal, a positive number if `a > b`."
//   * spec §14.2 (v0.360) admits the RECORD as that `U`: "`where T: IFoo` |
//     Non-nullable types conforming to `IFoo`: classes implementing it,
//     **records and enums implementing it**, interfaces extending it, and
//     primitives conforming through their standard-library declarations …".
//
// THE DEFECT (MEASURED on the base, r30-c1 @ bc729a887, with the issue's own
// repro — `record Pt(tag: int, cents: int): IComparable<Pt>` whose `CompareTo`
// orders by `cents`).
//
//   * THE ORDER was the record's FIRST FIELD, not its `CompareTo`: the program
//     printed `3` (the LAST inserted element, i.e. the raw `tag`) where the
//     maximum by `CompareTo` is `Pt(1, 30)`.
//   * THE RESULT was MEMORY-UNSAFE: the accumulator stayed the `int` DEFAULT
//     (a 4-byte word where the 8-byte record is expected), so the second
//     field read ran off the end of the result slot —
//     "AddressSanitizer: stack-buffer-overflow … READ of size 4".
//
// The defect site was `src/codegen/LlvmBackend_Calls.cpp`'s
// `Emitter::tryLowerCollectionInstanceCall`, the SELECTOR `Min`/`Max` arm: the
// accumulator is keyed off `uRef->primitive` (a `Kind::Primitive` test a
// record never satisfies), and the POINTER-`U` arm that dispatches `CompareTo`
// admits only a `Class` / `Interface` `U` — so a record `U` reached the
// NUMERIC arm and was compared as an `int`. The no-selector sibling already
// had the RECORD FOLD (fixes #8092 / #8140); the selector arm had none.
//
// ⇒ EVERY ROW HERE IS POSITIVE AND RED ON THE BASE: the program must COMPILE,
// RUN and PRINT the expected values. A refusal, a wrong order and the
// out-of-bounds read are all observed as a FAILURE of the row.
//
// The CONTROLS (an `int` `U`, a class `U`) are green on the base and pin
// nothing, so they are NOT gtest rows: they are in the lane's
// `corpus-candidates/` directory with the deciding spec sentence.
//
// New tests use the `runAot` oracle only (the in-process JIT harness is
// deprecated), and the memory-safety row uses the checked oracle
// (`runAotChecked`), so the out-of-bounds read is caught by the sanitizer
// rather than by a wrong number.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The program's stdout, verbatim. "<did-not-run>" when the program was
// rejected, crashed or timed out.
std::string out(const std::string& program) {
    auto r = runAot(program);
    if (!r.ran) return std::string("<did-not-run>");
    return r.stdoutText;
}

// The issue's own program: a two-field record whose `CompareTo` orders by the
// SECOND field, so the two orders (raw first field vs. `CompareTo`) disagree.
std::string progTwoFields(const std::string& call) {
    return R"(module M;
public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents < other.cents then return -1; end if;
    if cents > other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;
public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30)); a.Add(new Pt(2, 10)); a.Add(new Pt(3, 20));
)" + call + R"(
  end Main;
end Program;
)";
}

// The same record, but its `CompareTo` orders the OTHER way round — so the
// maximum by `CompareTo` is the element with the SMALLEST `cents`, and the
// raw-first-field order cannot coincide with it.
std::string progReversed(const std::string& call) {
    return R"(module M;
public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents > other.cents then return -1; end if;
    if cents < other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;
public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30)); a.Add(new Pt(2, 10)); a.Add(new Pt(3, 20));
)" + call + R"(
  end Main;
end Program;
)";
}

}  // namespace

// The issue's own repro, verbatim: the `Max` over a record `U` must be the
// element with the LARGEST `cents` (`Pt(1, 30)`), and the result must be the
// whole record.
//
// MEASURED on the base: the program printed `3` (the raw `tag` order) and
// then ASan reported the stack-buffer-overflow on the second field read.
BEZEL_TEST(linq_minmax_selector_record_u_9367,
           max_over_a_user_record_u_orders_by_the_record_compare_to) {
    BEZEL_EXPECT_EQ(
        out(progTwoFields(
            "    var hi := a.Max(lambda(p) => p);\n"
            "    Console.WriteLine(hi.tag);\n"
            "    Console.WriteLine(hi.cents);")),
        "1\n30\n");
}

// The `Min` sibling: the element with the SMALLEST `cents` is `Pt(2, 10)`.
//
// MEASURED on the base: the program printed `1` (the raw `tag` order) and
// then the same out-of-bounds read.
BEZEL_TEST(linq_minmax_selector_record_u_9367,
           min_over_a_user_record_u_orders_by_the_record_compare_to) {
    BEZEL_EXPECT_EQ(
        out(progTwoFields(
            "    var lo := a.Min(lambda(p) => p);\n"
            "    Console.WriteLine(lo.tag);\n"
            "    Console.WriteLine(lo.cents);")),
        "2\n10\n");
}

// THE ORDER IS THE RECORD'S `CompareTo`, NOT THE RAW FIRST FIELD. With a
// REVERSED `CompareTo` the maximum is the element with the SMALLEST `cents`
// (`Pt(2, 10)`) — the opposite of the raw-`tag` order the base produced.
//
// MEASURED on the base: the program printed `3` (the raw `tag` order).
BEZEL_TEST(linq_minmax_selector_record_u_9367,
           max_over_a_user_record_u_follows_a_reversed_compare_to) {
    BEZEL_EXPECT_EQ(
        out(progReversed(
            "    var hi := a.Max(lambda(p) => p);\n"
            "    Console.WriteLine(hi.tag);\n"
            "    Console.WriteLine(hi.cents);")),
        "2\n10\n");
}

// The `U` is the selector's RETURN TYPE, so the selector may PROJECT onto a
// record that is not the element's own type: `Array<int>` projected onto
// `Pt(x, -x)` orders by `cents` = `-x`, so the maximum is `x = 1`.
//
// MEASURED on the base: the program printed `3` (the raw first field of the
// projection, i.e. `x`) and then the out-of-bounds read.
BEZEL_TEST(linq_minmax_selector_record_u_9367,
           max_projected_onto_a_user_record_u_orders_by_the_record_compare_to) {
    BEZEL_EXPECT_EQ(
        out(R"(module M;
public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents < other.cents then return -1; end if;
    if cents > other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;
public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(3); a.Add(1); a.Add(2);
    var hi := a.Max(lambda(x) => new Pt(x, 0 - x));
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
  end Main;
end Program;)"),
        "1\n-1\n");
}

// The GENERIC-BODY twin: inside a generic body the selector's result type
// `U` is a type PARAMETER, and spec §3.6 rule 2 (v0.360) evaluates the
// body's use of it "at each instantiation, after substituting the type
// arguments" — so at the `Pt` instantiation the order is the RECORD's own
// `CompareTo` there too.
//
// MEASURED on the base: the program printed `30` (not the record's
// `CompareTo` order).
BEZEL_TEST(linq_minmax_selector_record_u_9367,
           max_over_a_user_record_u_inside_a_generic_body) {
    BEZEL_EXPECT_EQ(
        out(R"(module M;
public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents < other.cents then return -1; end if;
    if cents > other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;
public class Program
  static method H<T,U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U> => a.Max(f);
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30)); a.Add(new Pt(2, 10)); a.Add(new Pt(3, 20));
    var hi := H(a, lambda(p) => p);
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
  end Main;
end Program;)"),
        "1\n30\n");
}

// The MEMORY-SAFETY half: the accumulator must hold the WHOLE record, so the
// field reads are in bounds. Run under the checked oracle, the base's
// out-of-bounds read aborts the program (a non-zero exit / an ASan report),
// while the fixed build prints the values and exits 0.
//
// The program is the issue's own repro, so this row pins the ISSUE's program
// and not a paraphrase of it.
BEZEL_TEST(linq_minmax_selector_record_u_9367,
           user_record_u_max_reads_no_out_of_bounds) {
    auto r = runAotChecked(progTwoFields(
        "    var hi := a.Max(lambda(p) => p);\n"
        "    Console.WriteLine(hi.tag);\n"
        "    Console.WriteLine(hi.cents);"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n30\n");
}
