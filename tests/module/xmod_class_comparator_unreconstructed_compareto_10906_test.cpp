// Issue #10906, two modules: an imported generic class whose CompareTo names a
// sibling type, as the element of Sort and the key of the sorted collections.
//
// Such a body cannot be rebuilt in the importer (#783), so the only function is
// the one the exporter compiled at the placeholder layout. The comparator uses
// it unless the instantiation moves a member that the body reads: V of
// Box<string> comes after an X that is wider than an `int`. Such an
// instantiation is refused (§14.1, §2.8.2, v0.368). On the base the body was
// called, and it read V at the offset that V has beside an `int`.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

const char* kLib = R"(module Lib;
public class Cmp
  public static method Diff(a: int, b: int): int => a - b;
end Cmp;
public class Box<T>: IComparable<Box<T>>
  public X: T;
  public V: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; end constructor;
  public method CompareTo(other: Box<T>): int => Cmp.Diff(this.V, other.V);
end Box;
public class Tag<T>: IComparable<Tag<T>>
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method CompareTo(other: Tag<T>): int => Cmp.Diff(this.V, other.V);
end Tag;
public class Fst<T>: IComparable<Fst<T>>
  public V: int;
  public X: T;
  public constructor(x: T, v: int) this.X := x; this.V := v; end constructor;
  public method CompareTo(other: Fst<T>): int => Cmp.Diff(this.V, other.V);
end Fst;
public class Mid<T>: IComparable<Mid<T>>
  public V: int;
  public X: T;
  public W: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; this.W := 9 - v; end constructor;
  public method CompareTo(other: Mid<T>): int => Cmp.Diff(this.V, other.V);
end Mid;
public class Slot<T>: IComparable<Slot<T>>
  public V: int;
  public X: T;
  public W: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; this.W := 9 - v; end constructor;
  public virtual method P(): int => this.V;
  public method CompareTo(other: Slot<T>): int => Cmp.Diff(this.P(), other.P());
end Slot;
)";

// `body` starts at line 8.
JitResult run(const std::string& elem, const std::string& firstArg,
              const std::string& body) {
    const std::string make = " := new " + elem + "(" + firstArg;
    return runAotModules(
        {ModuleSource{"Lib", kLib},
         ModuleSource{"App", R"(module App;
import Lib;
public class Program
  public static method Main(): int
    using var a)" + make + "3);\n    using var b" + make +
                                 "1);\n    using var c" + make + "2);\n" +
                                 body + "    return 0;\n  end Main;\nend Program;\n"}},
        "App");
}

// The program is refused once, at `line`, and nothing else is said about Box.
void expectRefusedOnce(const std::string& body, const char* line) {
    const JitResult r = run("Box<string>", "\"q\", ", body);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, ".bzl:"), 1);
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "`Box` cannot be ordered here"), 1);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is not supported yet at this instantiation"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, line));
}

}  // namespace

BEZEL_TEST(xmod_class_comparator_unreconstructed_10906, sort_at_another_layout_is_refused) {
    expectRefusedOnce(
        "    var l := new Array<Box<string>>();\n"
        "    l.Add(a); l.Add(b); l.Add(c);\n"
        "    l.Sort();\n"
        "    for var e in l do Console.Write(e.V.ToString()); end for;\n",
        ":10:");
}

BEZEL_TEST(xmod_class_comparator_unreconstructed_10906, sorted_at_another_layout_is_refused) {
    expectRefusedOnce(
        "    var l := new Array<Box<string>>();\n"
        "    l.Add(a); l.Add(b); l.Add(c);\n"
        "    for var e in l.Sorted() do Console.Write(e.V.ToString()); end for;\n",
        ":10:");
}

BEZEL_TEST(xmod_class_comparator_unreconstructed_10906, sorted_set_at_another_layout_is_refused) {
    expectRefusedOnce(
        "    var s := new SortedSet<Box<string>>();\n"
        "    s.Add(a); s.Add(b); s.Add(c);\n"
        "    for var e in s do Console.Write(e.V.ToString()); end for;\n",
        ":8:");
}

BEZEL_TEST(xmod_class_comparator_unreconstructed_10906, sorted_dictionary_at_another_layout_is_refused) {
    expectRefusedOnce(
        "    var s := new SortedDictionary<Box<string>, int>();\n"
        "    s[a] := 3; s[b] := 1; s[c] := 2;\n"
        "    for var e in s do Console.Write(e.Value.ToString()); end for;\n",
        ":8:");
}

namespace {

// Every consumer of the comparator, each of which prints 123.
std::string all(const std::string& elem) {
    return "    var l := new Array<" + elem + ">();\n" + R"(
    l.Add(a); l.Add(b); l.Add(c);
    for var e in l.Sorted() do Console.Write(e.V.ToString()); end for;
    for var e in l.OrderBy(lambda(q) => q) do Console.Write(e.V.ToString()); end for;
    l.Sort();
    for var e in l do Console.Write(e.V.ToString()); end for;
    var s := new SortedSet<)" + elem + R"(>();
    s.Add(a); s.Add(b); s.Add(c);
    for var e in s do Console.Write(e.V.ToString()); end for;
    var d := new SortedDictionary<)" + elem + R"(, int>();
    d[a] := 3; d[b] := 1; d[c] := 2;
    for var e in d do Console.Write(e.Value.ToString()); end for;
)";
}

}  // namespace

// A control: green on the base, red when the comparator refuses every CompareTo
// whose body the importer cannot rebuild. Tag has no field of type T.
BEZEL_TEST(xmod_class_comparator_unreconstructed_10906, the_placeholder_layout_is_ordered) {
    const JitResult box = run("Box<int>", "7, ", all("Box<int>"));
    BEZEL_EXPECT_TRUE(box.ran);
    BEZEL_EXPECT_EQ(box.stdoutText, "123123123123123");
    const JitResult tag = run("Tag<string>", "", all("Tag<string>"));
    BEZEL_EXPECT_TRUE(tag.ran);
    BEZEL_EXPECT_EQ(tag.stdoutText, "123123123123123");
}

// A control: green on the base, red when the comparator refuses every layout
// that differs from the placeholder's. V lies before the field of type T, so it
// is where the body reads it. In Mid and Slot the string moves W, which the body
// does not read; in Slot it reads V through a virtual member.
BEZEL_TEST(xmod_class_comparator_unreconstructed_10906, a_member_that_does_not_move_is_ordered) {
    const JitResult fst = run("Fst<string>", "\"q\", ", all("Fst<string>"));
    BEZEL_EXPECT_TRUE(fst.ran);
    BEZEL_EXPECT_EQ(fst.stdoutText, "123123123123123");
    const JitResult mid = run("Mid<string>", "\"q\", ", all("Mid<string>"));
    BEZEL_EXPECT_TRUE(mid.ran);
    BEZEL_EXPECT_EQ(mid.stdoutText, "123123123123123");
    const JitResult slot = run("Slot<string>", "\"q\", ", all("Slot<string>"));
    BEZEL_EXPECT_TRUE(slot.ran);
    BEZEL_EXPECT_EQ(slot.stdoutText, "123123123123123");
}
