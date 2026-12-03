// Regression tests for issue #9444 -- the comparator thunk for an ENUM or
// RECORD element picked the FIRST declared `CompareTo` by name, so
// `Sort()` / `Sorted()` / `OrderBy` called the wrong overload when a
// `CompareTo(other: int)` was declared before `CompareTo(other: E)`.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §14.2 *Interface conformance* rule 2 (v0.360): the type conforms to
//     `IComparable<E>` by declaring the MATCHING member -- the overload whose
//     parameter is `E`. Overloads are legal (spec §22.6), and an overload that
//     takes some other type is not that member.
//   * spec §10.5 *Ordering* (v0.360): "for interface-constrained generics such
//     as `Sort` and `OrderBy`, by implementing `IComparable<E>`".
//   * stdlib §4.4 (v0.360): `Sort()` / `Sorted()` "for a concrete element type
//     the natural-order comparer is that type's own `CompareTo`";
//     stdlib §2.8 (`IComparable<T>`): "`a.CompareTo(b)` returns a negative number if `a < b`".
//
// THE DEFECT. `buildEnumCompareToThunk` / `buildRecordCompareToThunk` looked
// the member up with `findMethodByName(decl, "CompareTo")`, which returns the
// FIRST member of that name. `CompareTo(other: int): int => 0` declared before
// the real one was called instead, so no element was ever reordered (for an
// `int`-backed enum the two overloads even share a lowered signature, so the
// thunk's ABI check could not tell them apart).
//
// Oracle: stdout (the order of the elements), via `runAot`.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// The enum of the issue's repro, VERBATIM: the `int` overload comes FIRST and
// always returns 0; the `Prio` overload REVERSES the ordinal order.
const char* kPrio =
    "module P;\n"
    "enum Prio: IComparable<Prio>\n"
    "  Low, Medium, High;\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: Prio): int =>\n"
    "    (if int(this) < int(other) then 1\n"
    "     elif int(this) > int(other) then -1\n"
    "     else 0);\n"
    "end Prio;\n";

// The record twin: `R(V)` ordered DESCENDING by V through `CompareTo(R)`.
const char* kRec =
    "module P;\n"
    "record R(V: int): IComparable<R>\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: R): int => other.V - V;\n"
    "end R;\n";

}  // namespace

// Row 1: the issue's own enum repro, verbatim. Input order Low, High, Medium
// (`021`); the order `CompareTo(Prio)` defines is High, Medium, Low (`210`).
// MEASURED on the base: `021` (the `int` overload, always 0, was called).
BEZEL_TEST(comparator_thunk_compareto_overload_9444, enum_sort_calls_the_overload_taking_the_enum) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<Prio>(3, Prio.Low);\n"
                    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n"
                    "    a.Sort();\n"
                    "    Console.WriteLine(int(a[0]).ToString() + int(a[1]).ToString() + "
                    "int(a[2]).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210\n");
}

// Row 2: the record twin. Elements V = 0, 2, 1; the order `CompareTo(R)`
// defines is descending V: `210`. MEASURED on the base: `012`.
BEZEL_TEST(comparator_thunk_compareto_overload_9444, record_sort_calls_the_overload_taking_the_record) {
    auto r = runAot(std::string(kRec) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<R>(3, new R(0));\n"
                    "    a[0] := new R(0); a[1] := new R(2); a[2] := new R(1);\n"
                    "    a.Sort();\n"
                    "    Console.WriteLine(a[0].V.ToString() + a[1].V.ToString() + "
                    "a[2].V.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210\n");
}

// Row 3: `OrderBy` over the ENUM itself as the key shares the enum thunk (the
// #8384 key path, spec §10.5: "interface-constrained generics such as `Sort`
// and `OrderBy`"). Same input; the order `CompareTo(Prio)` defines is `210`.
BEZEL_TEST(comparator_thunk_compareto_overload_9444, enum_orderby_key_calls_the_overload_taking_the_enum) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<Prio>(3, Prio.Low);\n"
                    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n"
                    "    for var e in a.OrderBy(lambda(e) => e) do Console.Write(int(e).ToString()); end for;\n"
                    "    Console.WriteLine();\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210\n");
}

// Row 4: the record twin of row 3.
BEZEL_TEST(comparator_thunk_compareto_overload_9444, record_orderby_key_calls_the_overload_taking_the_record) {
    auto r = runAot(std::string(kRec) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<R>(3, new R(0));\n"
                    "    a[0] := new R(0); a[1] := new R(2); a[2] := new R(1);\n"
                    "    for var e in a.OrderBy(lambda(e) => e) do Console.Write(e.V.ToString()); end for;\n"
                    "    Console.WriteLine();\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210\n");
}

// Row 5: `Sorted()` is the copy form of `Sort()` (stdlib §4.4) and shares the
// comparator; the receiver keeps its order (`021`), the copy is `210`.
BEZEL_TEST(comparator_thunk_compareto_overload_9444, enum_sorted_copy_calls_the_overload_taking_the_enum) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<Prio>(3, Prio.Low);\n"
                    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n"
                    "    using var s := a.Sorted();\n"
                    "    Console.WriteLine(int(s[0]).ToString() + int(s[1]).ToString() + "
                    "int(s[2]).ToString() + \" \" + int(a[0]).ToString() + int(a[1]).ToString() + "
                    "int(a[2]).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210 021\n");
}
