// Spec-derived regression test for issue #9811.
//
// SPEC §27.6 (v0.360): "A property reference produces the getter; its type is
// `(Receiver) -> PropertyType` for instance properties and `() ->
// PropertyType` for static properties." §26.5 rule 2 (v0.360): "The
// type-qualified references §27.6 forms over an instance property or an
// extension method (`string.Length`, `IEnumerable<int>.Count`) are
// formations, not such accesses, and are unaffected."
//
// THE DEFECT: the type-qualified reference `T.P` over an INSTANCE property
// was never formed. `string.Length` was refused with "type 'string' has no
// static method or property 'Length' (§3.4)"; `DateTime.Year`,
// `StringBuilder.Length` and `Stopwatch.Elapsed` with "'DateTime' has no
// static method or property 'Year' (§3.4)" (#9541's refusal); a user
// `Box.Size` was typed as the property's VALUE, so `var f: (Box) -> int :=
// Box.Size;` was refused (§5.1) and `var n := Box.Size;` read a degraded 0.
//
// Every row below is RED on the pre-fix compiler and GREEN with the fix,
// except the two named CONTROLS at the end (base-green by design). The rows
// loop 200x under the checked (ASan) oracle, so a getter closure or a string
// result that leaks or is over-released shows up.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string prog(const std::string& decls, const std::string& body) {
    return "module M;\n"
           "import System.Diagnostics;\n" +
           decls +
           "class C\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

void expectRuns(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

void expectRejected(const std::string& src, const char* needle) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
}

}  // namespace

// §27.6 (v0.360), the issue's repro: `names.Select(string.Length)` — the
// getter `(string) -> int` (stdlib §9.6 `Length: int`) as a §5 selector.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           string_length_select_selector_spec_27_6) {
    expectRuns(prog("",
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var names: Array<string> := [\"ab\", \"cde\"];\n"
                    "      for var n in names.Select(string.Length) do\n"
                    "        t := t + n;\n"
                    "      end;\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "1000\n");
}

// §27.6 (v0.360), the issue's repro: a typed function local, and the formed
// type in a target-less `var` (§27.6 *formed type*).
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           string_length_typed_and_inferred_local_spec_27_6) {
    expectRuns(prog("",
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var f: (string) -> int := string.Length;\n"
                    "      var g := string.Length;\n"
                    "      var e: (string) -> bool := string.IsEmpty;\n"
                    "      t := t + f(\"hello\") + g(\"ab\");\n"
                    "      if e(\"\") and not e(\"x\") then t := t + 1; end;\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "1600\n");
}

// stdlib §2.5 `DateTime.Year: int`, §3.1 `StringBuilder.Length: int`, §8.1
// `Stopwatch.Elapsed: TimeSpan` — the built-in heads' instance properties.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           builtin_head_instance_properties_spec_27_6) {
    expectRuns(prog("",
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var y: (DateTime) -> int := DateTime.Year;\n"
                    "      var sb := new StringBuilder();\n"
                    "      sb.Append(\"xyz\");\n"
                    "      var sl: (StringBuilder) -> int := StringBuilder.Length;\n"
                    "      var sw := new Stopwatch();\n"
                    "      var el: (Stopwatch) -> TimeSpan := Stopwatch.Elapsed;\n"
                    "      t := t + y(new DateTime(2000, 1, 1)) - 2000 + sl(sb);\n"
                    "      t := t + el(sw).Days;\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "600\n");
}

// §27.6 (v0.360) over a USER class's `string` property: the getter borrows
// its receiver and its `string` result follows §28 (a computed string, so an
// over-release or a leak of it shows); typed, target-less and as a selector.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           user_class_string_property_getter_spec_27_6) {
    expectRuns(prog("class Person\n"
                    "  public property Name: string;\n"
                    "  public constructor(n: string)\n"
                    "    Name := n;\n"
                    "  end constructor;\n"
                    "end Person;\n",
                    "    var total := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      using var ps := new OwningArray<Person>();\n"
                    "      ps.Add(new Person(\"ann\" + i.ToString()));\n"
                    "      ps.Add(new Person(\"bob\"));\n"
                    "      var get: (Person) -> string := Person.Name;\n"
                    "      var g2 := Person.Name;\n"
                    "      total := total + get(ps[0]).Length + g2(ps[1]).Length;\n"
                    "      var s := get(ps[0]);\n"
                    "      total := total + s.Length;\n"
                    "      using var lits := new OwningArray<Person>();\n"
                    "      lits.Add(new Person(\"cd\"));\n"
                    "      for var n in lits.Select(Person.Name) do\n"
                    "        total := total + n.Length;\n"
                    "      end;\n"
                    "    end;\n"
                    "    Console.WriteLine(total);\n"),
               "3180\n");
}

// §27.6 over a RECORD: §9.1 makes a positional field a public read-only
// property (`Point.X`), and a declared record property (`Row.Label`) forms
// alike.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           record_positional_and_declared_property_spec_27_6) {
    expectRuns(prog("record Point(X: int, Y: int);\n"
                    "record Row\n"
                    "  public property Label: string;\n"
                    "  public constructor(l: string)\n"
                    "    Label := l;\n"
                    "  end constructor;\n"
                    "end Row;\n",
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var pts: Array<Point> := [new Point(1, 2), new Point(3, 4)];\n"
                    "      for var x in pts.Select(Point.X) do\n"
                    "        t := t + x;\n"
                    "      end;\n"
                    "      var fy: (Point) -> int := Point.Y;\n"
                    "      t := t + fy(pts[1]);\n"
                    "      var rows: Array<Row> := [new Row(\"a\"), new Row(\"bc\")];\n"
                    "      for var l in rows.Select(Row.Label) do\n"
                    "        t := t + l.Length;\n"
                    "      end;\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "2200\n");
}

// §27.6 in every function-typed position: an argument, a `return`, a property
// store, and the built-in heads at typed locals.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           argument_return_and_property_store_positions_spec_27_6) {
    expectRuns("module M;\n"
               "class Holder\n"
               "  public property G: (string) -> int;\n"
               "  public constructor()\n"
               "    G := string.Length;\n"
               "  end constructor;\n"
               "end Holder;\n"
               "class C\n"
               "  static method Apply(f: (string) -> int, s: string): int\n"
               "    return f(s);\n"
               "  end Apply;\n"
               "  static method Make(): (string) -> int\n"
               "    return string.Length;\n"
               "  end Make;\n"
               "  public static method Main(): int\n"
               "    var t := 0;\n"
               "    for var i in 0 ..< 200 do\n"
               "      t := t + Apply(string.Length, \"abc\");\n"
               "      var m := Make();\n"
               "      t := t + m(\"de\");\n"
               "      var h := new Holder();\n"
               "      t := t + h.G(\"f\");\n"
               "      var y: (DateTime) -> int := DateTime.Year;\n"
               "      t := t + y(new DateTime(2000, 1, 1)) - 2000;\n"
               "      var sb := new StringBuilder();\n"
               "      sb.Append(\"xyz\");\n"
               "      var sl: (StringBuilder) -> int := StringBuilder.Length;\n"
               "      t := t + sl(sb);\n"
               "    end;\n"
               "    Console.WriteLine(t);\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n",
               "1800\n");
}

// §27.6: "Where a slot needs a §5.1 conversion ... formation synthesizes an
// adapter, and the adapter is the function value: its formed type is the
// target's" — an `int` getter at `long` and `double` return slots, and a
// `string` getter at a `string?` one.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           return_slot_adapter_conversions_spec_27_6) {
    expectRuns("module M;\n"
               "class Box\n"
               "  public property Size: int => 7;\n"
               "end Box;\n"
               "class Person\n"
               "  public property Name: string;\n"
               "  public constructor(n: string)\n"
               "    Name := n;\n"
               "  end constructor;\n"
               "end Person;\n"
               "class C\n"
               "  static method ApplyL(f: (string) -> long, s: string): long\n"
               "    return f(s);\n"
               "  end ApplyL;\n"
               "  static method MakeD(): (Box) -> double\n"
               "    return Box.Size;\n"
               "  end MakeD;\n"
               "  public static method Main(): int\n"
               "    var t: long := 0;\n"
               "    var d := 0.0;\n"
               "    for var i in 0 ..< 200 do\n"
               "      t := t + ApplyL(string.Length, \"abcd\");\n"
               "      var md := MakeD();\n"
               "      d := d + md(new Box());\n"
               "      var opt: (Person) -> string? := Person.Name;\n"
               "      var p := new Person(\"zz\");\n"
               "      var o := opt(p);\n"
               "      if o is not null then t := t + o.Length; end;\n"
               "      var bl: (Box) -> long := Box.Size;\n"
               "      t := t + bl(new Box());\n"
               "    end;\n"
               "    Console.WriteLine(t);\n"
               "    Console.WriteLine(d);\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n",
               "2600\n1400\n");
}

// §27.6 over a user class's COMPUTED instance property: typed and
// target-less (pre-fix the target-less `var g := Box.Size;` read the
// property's value off no receiver — a degraded 0).
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           user_computed_property_typed_and_inferred_spec_27_6) {
    expectRuns(prog("class Box\n"
                    "  public property Size: int => 7;\n"
                    "end Box;\n",
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var f: (Box) -> int := Box.Size;\n"
                    "      var g := Box.Size;\n"
                    "      var b := new Box();\n"
                    "      t := t + f(b) + g(b);\n"
                    "    end;\n"
                    "    Console.WriteLine(t);\n"),
               "2800\n");
}

// §27.6: "A property reference over a property whose declared type
// (nullability stripped) is a mint-announcing type — `Task`-family or
// iterable-family — is rejected at the formation site".
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           mint_announcing_property_reference_rejected_spec_27_6) {
    expectRejected(prog("class Job\n"
                        "  public property Work: Task<int>;\n"
                        "  public constructor()\n"
                        "    Work := Task.FromResult(1);\n"
                        "  end constructor;\n"
                        "end Job;\n",
                        "    var f: (Job) -> Task<int> := Job.Work;\n"),
                   "cannot form the property reference `Work`");
}

// §27.6: the reference's "parameter and return types unify with the target's
// under the standard implicit-conversion rules (§5.1)" — no §5.1 conversion
// takes `int` to `string`, so the formed getter does not fit the target.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           getter_at_unconvertible_target_rejected_spec_27_6) {
    expectRejected(prog("",
                        "    var f: (string) -> string := string.Length;\n"),
                   "not implicitly convertible to the target type (\xC2\xA7"
                   "5.1)");
}

// CONTROL (base-green by design): a STATIC property's type-qualified read is
// the value and its reference is `() -> P` (§27.6), unchanged by the fix.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           control_static_property_unchanged) {
    expectRuns(prog("class Box\n"
                    "  public static property Count: int => 9;\n"
                    "  public property Size: int => 7;\n"
                    "end Box;\n",
                    "    var n := Box.Count;\n"
                    "    var f: () -> int := Box.Count;\n"
                    "    Console.WriteLine(n);\n"
                    "    Console.WriteLine(f());\n"
                    "    Console.WriteLine(DateTime.MinValue.Year);\n"),
               "9\n9\n1\n");
}

// CONTROL (base-green by design): §26.5 rule 2 — a name that is neither a
// static member nor an instance property of the type names no member and
// keeps the §3.4 refusal.
BEZEL_TEST(sema_type_qualified_property_reference_9811,
           control_neither_static_nor_instance_member_refused) {
    expectRejected(prog("", "    var f := string.Lengthh;\n"),
                   "type 'string' has no static method or property 'Lengthh' "
                   "(\xC2\xA7""3.4)");
}
