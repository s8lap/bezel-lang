// Regression tests for issue #9397 -- `SortedSet<T>` (and `SortedDictionary<K,
// V>` keys) over an ENUM that declares `CompareTo` ordered by the ORDINAL, not
// by the `CompareTo`.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * stdlib §4.18 (v0.360): `SortedSet<T>` iterates "in ascending order";
//     stdlib §4.4: "for a concrete element type the natural-order comparer is
//     that type's own `CompareTo` (for example `int.CompareTo`, stdlib §9.1)"; stdlib §4.17
//     (`SortedDictionary`): "Ordering is defined by `K`'s
//     `IComparable<K>.CompareTo`".
//   * spec §10.5 *Ordering* (v0.360): "An enum that wants an order states it:
//     ... or, for interface-constrained generics such as `Sort` and `OrderBy`,
//     by implementing `IComparable<E>` as above."
//   * stdlib §2.8 (`IComparable<T>`): "`a.CompareTo(b)` returns a negative number if `a < b`".
//
// THE DEFECT. `buildSortedKeyComparator` had no arm for an enum; the enum (an
// inline integer, §10.3) fell to the `bz$sdcmp$i32` ordinal comparator.
//
// Oracle: stdout, via `runAot`.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// The issue's own enum, VERBATIM: `CompareTo` REVERSES the ordinal order, so
// the order it defines is `210` while the ordinal order is `012`.
const char* kPrio =
    "module M;\n"
    "enum Prio: IComparable<Prio>\n"
    "  Low, Medium, High;\n"
    "\n"
    "  public method CompareTo(other: Prio): int =>\n"
    "    (if int(this) < int(other) then 1\n"
    "     elif int(this) > int(other) then -1\n"
    "     else 0);\n"
    "end Prio;\n";

}  // namespace

// Row 1: the issue's own repro. MEASURED on the base: `012`.
BEZEL_TEST(sortedset_enum_compareto_9397, sortedset_iterates_in_the_enums_compare_to_order) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var s := new SortedSet<Prio>();\n"
                    "    s.Add(Prio.Low); s.Add(Prio.High); s.Add(Prio.Medium);\n"
                    "    for var e in s do Console.Write(int(e).ToString()); end for;\n"
                    "    Console.WriteLine();\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210\n");
}

// Row 2: `First` / `Last` read the SAME comparator (stdlib §4.18: the smallest
// and largest element by the set's order): High then Low. MEASURED on the
// base: `02`.
BEZEL_TEST(sortedset_enum_compareto_9397, sortedset_first_and_last_follow_the_enums_compare_to_order) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var s := new SortedSet<Prio>();\n"
                    "    s.Add(Prio.Low); s.Add(Prio.High); s.Add(Prio.Medium);\n"
                    "    Console.WriteLine(int(s.First).ToString() + int(s.Last).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "20\n");
}

// Row 3: `SortedDictionary<Prio, int>` keys go through the same comparator
// (stdlib §4.17). Iteration `210`, `FirstKey`/`LastKey` `20`. MEASURED on the
// base: `012` / `02`.
BEZEL_TEST(sortedset_enum_compareto_9397, sorteddictionary_keys_follow_the_enums_compare_to_order) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var d := new SortedDictionary<Prio, int>();\n"
                    "    d.Add(Prio.Low, 1); d.Add(Prio.High, 3); d.Add(Prio.Medium, 2);\n"
                    "    for var e in d do Console.Write(int(e.Key).ToString()); end for;\n"
                    "    Console.WriteLine();\n"
                    "    Console.WriteLine(int(d.FirstKey).ToString() + int(d.LastKey).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "210\n20\n");
}
