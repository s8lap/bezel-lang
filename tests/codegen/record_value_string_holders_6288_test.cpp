// fix #6288 / #9571 / #11387 (§37.8 *Held while referenced*, §9.7, v0.387): a
// record value is a bit copy, and the strings in it lived only as long as the
// place it was copied from. A local variable, the value a function returns and
// a temporary now hold them.
//
// Every row is a heap-use-after-free without the fix (measured: each program
// compiled by the compiler of the base commit and run under ASan). Each runs
// its body in a loop, so a reference that is taken and not given back is a leak
// that LeakSanitizer reports.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;

namespace {

// `holder.P` is a record whose string the holder's destructor gives back.
const char* const kHolder =
    "module M;\n"
    "import System; import System.Collections;\n"
    "import System.Collections.Linq; import System.Threading.Tasks;\n"
    "record Bx(Value: string);\n"
    "class Holder\n"
    "  public readonly property P: Bx := new Bx(\"h\" + \"i\");\n"
    "end Holder;\n"
    "public class Program\n";

std::string program(const std::string& members, const std::string& body) {
    return kHolder + members +
           "  public static method Main(): int\n"
           "    var t := 0;\n"
           "    for var i in 0..<60 do\n" +
           body +
           "    end;\n"
           "    Console.WriteLine(t);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* const kGet =
    "  static method Get(): Bx\n"
    "    using var h := new Holder();\n"
    "    return h.P;\n"
    "  end Get;\n";

void expectClean(const std::string& source, const char* expected) {
    auto r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(expected));
}

}  // namespace

// The program of #6288.
BEZEL_TEST(record_value_string_holders_6288,
           record_of_a_dying_object_returned_spec_37_8) {
    expectClean(program(kGet,
        "      var r := Program.Get();\n"
        "      t := t + r.Value.Length;\n"), "120\n");
}

// The program of #9571: the local `v` holds the strings the deserializer made,
// and the record built from its components is the function's result.
BEZEL_TEST(record_value_string_holders_6288,
           deserialized_record_rebuilt_and_returned_9571_spec_37_8) {
    expectClean(
        "module M;\n"
        "import System.Serialization;\n"
        "public record Person(Name: string, Age: int, Active: bool): "
        "ISerializable, IDeserializable;\n"
        "public class Program\n"
        "  static method P1(text: string): Person\n"
        "    using var d := new JsonDeserializer(text);\n"
        "    var v := Person.Deserialize(d);\n"
        "    return new Person(v.Name, v.Age, v.Active);\n"
        "  end P1;\n"
        "  public static method Main()\n"
        "    var text := \"{\\\"Name\\\": \\\"Zoe\\\", \\\"Age\\\": 30, "
        "\\\"Active\\\": true}\";\n"
        "    for var i in 0..<100 do\n"
        "      var q := P1(text);\n"
        "      if q.Name <> \"Zoe\" then Console.WriteLine(\"wrong\"); end;\n"
        "    end;\n"
        "    Console.WriteLine(\"ok\");\n"
        "  end Main;\n"
        "end Program;\n",
        "ok\n");
}

// The program of #11387: the callee returns its parameter, a copy of an entry
// of a dictionary that ends before the variable is read.
BEZEL_TEST(record_value_string_holders_6288,
           entry_returned_by_an_extension_and_assigned_11387_spec_37_8) {
    expectClean(
        "module A;\n"
        "import System; import System.Collections;\n"
        "extension Array<T>\n"
        "  public method Keep(x: T): T => x;\n"
        "end extension;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var b := new DictionaryEntry<string, string>(\"\", \"\");\n"
        "      if i >= 0 then\n"
        "        var d := new Dictionary<string, string>();\n"
        "        d.Add($\"k{i}\", $\"v{i}\");\n"
        "        var a := new Array<DictionaryEntry<string, string>>();\n"
        "        for var e in d do b := a.Keep(e); end for;\n"
        "      end if;\n"
        "      n := n + b.Key.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}

// The value of a `return` is held while each `finally` body on its way runs.
BEZEL_TEST(record_value_string_holders_6288,
           record_returned_through_two_finally_bodies_spec_37_8) {
    expectClean(program(
        "  static method Get(): Bx\n"
        "    var s := \"q\" + \"r\";\n"
        "    try\n"
        "      try\n"
        "        using var h := new Holder();\n"
        "        return h.P;\n"
        "      finally\n"
        "        s := s + \"x\";\n"
        "      end;\n"
        "    finally\n"
        "      s := s + \"y\";\n"
        "    end;\n"
        "  end Get;\n",
        "      var r := Program.Get();\n"
        "      t := t + r.Value.Length;\n"), "120\n");
}

// A lambda returns as a method does; the second call's result is a temporary.
BEZEL_TEST(record_value_string_holders_6288,
           record_returned_by_a_lambda_spec_37_8) {
    expectClean(program("",
        "      var f := lambda(): Bx => do\n"
        "        using var h := new Holder(); return h.P;\n"
        "      end;\n"
        "      var r := f();\n"
        "      t := t + r.Value.Length + f().Value.Length;\n"), "240\n");
}

// The result passes through two callers and is an argument.
BEZEL_TEST(record_value_string_holders_6288,
           record_forwarded_and_passed_as_argument_spec_37_8) {
    expectClean(program(std::string(kGet) +
        "  static method Two(): Bx => Program.Get();\n"
        "  static method Three(): Bx\n"
        "    return Program.Two();\n"
        "  end Three;\n"
        "  static method Use(b: Bx): int => b.Value.Length;\n",
        "      t := t + Program.Use(Program.Three());\n"), "120\n");
}

// Each operand that can give the variable its value: `??` and `!`.
BEZEL_TEST(record_value_string_holders_6288,
           nullable_record_result_coalesced_spec_37_8) {
    expectClean(program(
        "  static method Get(k: int): Bx?\n"
        "    using var h := new Holder();\n"
        "    if k mod 2 = 0 then return null; end;\n"
        "    return h.P;\n"
        "  end Get;\n",
        "      var r := Program.Get(i) ?? Program.Get(1)!;\n"
        "      var q := Program.Get(3)!;\n"
        "      t := t + r.Value.Length + q.Value.Length;\n"), "240\n");
}

// `:=` and `??=` give a variable the strings of an object that ends first.
BEZEL_TEST(record_value_string_holders_6288,
           record_assigned_from_a_dying_object_spec_37_8) {
    expectClean(program("",
        "      var b := new Bx(\"\");\n"
        "      var c: Bx? := null;\n"
        "      if i >= 0 then\n"
        "        using var h := new Holder();\n"
        "        b := h.P; c ?" "?= h.P; b := b;\n"
        "      end;\n"
        "      t := t + b.Value.Length;\n"
        "      if c is not null then t := t + c.Value.Length; end;\n"),
        "240\n");
}

// The accumulator of `Aggregate` is given back at each step.
BEZEL_TEST(record_value_string_holders_6288,
           record_accumulator_of_aggregate_spec_37_8) {
    expectClean(program(kGet,
        "      var xs: Array<int> := [1, 2, 3];\n"
        "      var a := xs.Aggregate(new Bx(\"s\"),\n"
        "                            lambda(acc: Bx, k: int): Bx => "
        "Program.Get());\n"
        "      t := t + a.Value.Length;\n"), "120\n");
}
