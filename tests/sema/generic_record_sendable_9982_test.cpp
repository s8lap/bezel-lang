// fix #9982, #10879 (§30.14 / §35.12 / §3.6 rule 2, v0.366): a value type's
// sendability is judged from the type of EVERY component, at the instantiation.
//
// §30.14: "a record is sendable iff it is not borrow-bearing and every field's
// type is sendable, an inline array (§15.1) iff its element type is sendable,
// and a choice per §35.12 — each kind's own components, recursively".
// §35.12: "Borrow-bearing choices are never sendable (they carry origin-domain
// borrows)." §3.6 rule 2: "For a generic type or member, the property is
// evaluated at each instantiation, after substituting the type arguments."
//
// Before the fix the record rule had no case for a choice-typed field and
// ended in "accept unknown", so a borrow crossed a domain inside a record
// (#10879, a use-after-free); and it read a generic record's field as the
// declaration's bare `T`, so every generic record was refused (#9982).
//
// stdlib §4.19 admits only "sendable value types and `string`" as the element
// of a `FrozenArray<T>`; that check reads the same rule, so it had both faults.
//
// Every row is red on the base. The controls the base already answers
// correctly are conformance-corpus candidates.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

// Refused at compile time, with a diagnostic that contains both needles.
void expectRefused(const JitResult& r, const std::string& what,
                   const std::string& why) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(what) != std::string::npos &&
            d.message.find(why) != std::string::npos)
            found = true;
    if (!found) std::cout << diagnosticText(r);
    BEZEL_EXPECT_TRUE(found);
}

void expectRuns(const JitResult& r, const std::string& out) {
    if (r.diagnostics.hasErrors()) std::cout << diagnosticText(r);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const std::string kDecls =
    "module M;\n"
    "import System.Threading;\n"
    "public class Klass\n"
    "  public property M: int := 41;\n"
    "end Klass;\n"
    "public choice Ref\n"
    "  Some(K: Klass), None;\n"
    "end Ref;\n"
    "public choice Opt<T>\n"
    "  Some(V: T), None;\n"
    "end Opt;\n"
    "public record Box<T>(Value: T);\n";

// Need<T>() for each type in `calls`, one line each.
std::string needProgram(const std::string& decls, const std::string& calls) {
    return kDecls + decls +
           "public class C\n"
           "  public static method Need<X>(tag: int): int where X: sendable\n"
           "    return tag;\n"
           "  end Need;\n"
           "  public static method Main(): int\n" +
           calls +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

const char* const kFrozenElement =
    "FrozenArray<Box<Klass>> requires a sendable value type or string; "
    "Box<Klass> is not eligible";

}  // namespace

// #9982's literal repro. Base: refused, "field Value has type T".
BEZEL_TEST(generic_record_sendable_9982,
           a_generic_record_is_judged_at_its_instantiation_spec_30_14) {
    expectRuns(runAot("module M;\n"
                      "public record Box<T>(Value: T);\n"
                      "public class C\n"
                      "  public static method Need<X>(x: X): int where X: "
                      "sendable => 0;\n"
                      "  public static method Main(): int\n"
                      "    using var b := new Box<int>(1);\n"
                      "    Console.WriteLine(Need(b));\n"
                      "    return 0;\n"
                      "  end Main;\n"
                      "end C;\n"),
               "0\n");
}

// A parameter nested in the field's type is substituted too: a record of a
// record, an inline array, a choice, a record in a type argument.
BEZEL_TEST(generic_record_sendable_9982,
           a_nested_type_parameter_is_substituted_spec_3_6_rule_2) {
    expectRuns(runAot(needProgram(
                   "public record Outer<T>(I: Box<T>);\n"
                   "public record Deep<T>(O: Outer<Box<T>>);\n"
                   "public record Arr<T>(V: [2]T) where T: value;\n"
                   "public record Swap<A, B>(P: Pair<B, A>);\n"
                   "public record Pair<A, B>(X: A, Y: B);\n"
                   "type Id<T> := T;\n"
                   "public record Alias<T>(V: Box<Id<T>>);\n",
                   "    Console.WriteLine(Need<Outer<int>>(1));\n"
                   "    Console.WriteLine(Need<Deep<string>>(2));\n"
                   "    Console.WriteLine(Need<Arr<int>>(3));\n"
                   "    Console.WriteLine(Need<Swap<int, string>>(4));\n"
                   "    Console.WriteLine(Need<Box<Opt<int>>>(5));\n"
                   "    Console.WriteLine(Need<Alias<int>>(6));\n")),
               "1\n2\n3\n4\n5\n6\n");
}

// 200 generic records cross a domain and come back, as argument and as
// result, under AddressSanitizer and LeakSanitizer. The payload is an `int`:
// a string leaks on this route, in a generic record or not (#10895).
BEZEL_TEST(generic_record_sendable_9982,
           a_generic_record_crosses_a_domain_and_frees_everything_spec_30_14) {
    JitResult r = runAotChecked(
        "module M;\n"
        "import System;\n"
        "public record Box<T>(Value: T);\n"
        "public record Outer<T>(I: Box<T>);\n"
        "public class Worker\n"
        "  public static method Run(b: Outer<int>): Box<int>\n"
        "    return new Box<int>(b.I.Value + 1);\n"
        "  end Run;\n"
        "end Worker;\n"
        "public class C\n"
        "  public static async method Main(): Task<int>\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var t := Domain.Spawn(Worker.Run, new Outer<int>(new "
        "Box<int>(i)));\n"
        "      var b := await t;\n"
        "      total := total + b.Value;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    expectRuns(r, "20100\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
}

// #10879's literal repro. Base: it compiles, and ASan reports a
// heap-use-after-free of the Klass that Fill has disposed.
BEZEL_TEST(generic_record_sendable_9982,
           a_record_with_a_borrow_bearing_choice_field_is_refused_spec_35_12) {
    expectRefused(
        runAot("module M;\n"
               "import System.Threading;\n"
               "public class Klass\n"
               "  public property M: int := 41;\n"
               "end Klass;\n"
               "public choice Ref\n"
               "  Some(K: Klass), None;\n"
               "end Ref;\n"
               "public record Box(Value: Ref);\n"
               "public class C\n"
               "  public static method Fill(tx: ChannelSender<Box>)\n"
               "    using var k := new Klass();\n"
               "    tx.Send(new Box(Ref.Some(k)));\n"
               "  end Fill;\n"
               "  public static async method Main(): Task<int>\n"
               "    using var ch := new Channel<Box>();\n"
               "    using var tx := ch.NewSender();\n"
               "    C.Fill(tx);\n"
               "    var b := await ch.Receive();\n"
               "    case b.Value of\n"
               "      Some(var kk) => Console.WriteLine(kk.M),\n"
               "      None => Console.WriteLine(\"none\")\n"
               "    end;\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n"),
        "type argument `Box` of `Channel<T>` is not sendable", "§30.14");
}

// #10879's second shape: the same borrow through Domain.Spawn.
BEZEL_TEST(generic_record_sendable_9982,
           a_borrow_bearing_choice_field_does_not_reach_spawn_spec_35_12) {
    expectRefused(
        runAot("module M;\n"
               "import System;\n"
               "public class Klass\n"
               "  public property M: int := 41;\n"
               "end Klass;\n"
               "public choice Ref\n"
               "  Some(K: Klass), None;\n"
               "end Ref;\n"
               "public record Box(Value: Ref);\n"
               "public class Worker\n"
               "  public static method Run(b: Box): int => 1;\n"
               "end Worker;\n"
               "public class C\n"
               "  public static method Start(): owned Task<int>\n"
               "    using var k := new Klass();\n"
               "    return Domain.Spawn(Worker.Run, new Box(Ref.Some(k)));\n"
               "  end Start;\n"
               "  public static async method Main(): Task<int>\n"
               "    using var t := C.Start();\n"
               "    Console.WriteLine(await t);\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n"),
        "Domain.Spawn argument is not sendable", "§30.14");
}

// The refusal names the field and its choice.
BEZEL_TEST(generic_record_sendable_9982,
           the_refusal_names_the_choice_typed_field_spec_35_12) {
    expectRefused(runAot(needProgram("public record RB(V: Ref);\n",
                                     "    Console.WriteLine(Need<RB>(1));\n")),
                  "does not satisfy the constraint `where X: sendable`",
                  "field `V` has choice type `Ref` that is not sendable "
                  "(§35.12)");
}

// #10879's fourth shape: the choice is borrow-bearing only at this
// instantiation.
BEZEL_TEST(generic_record_sendable_9982,
           a_choice_field_is_judged_at_the_instantiation_spec_35_12) {
    expectRefused(runAot(needProgram(
                      "public record RO<T>(V: Opt<T>);\n",
                      "    Console.WriteLine(Need<RO<Klass>>(1));\n")),
                  "type argument `RO<Klass>`",
                  "field `V` has choice type `Opt` that is not sendable "
                  "(§35.12)");
}

// An array takes its element's answer (§30.14), and an `Object` element has
// none that can be verified (rule 3: "boxed contents and runtime types behind
// interfaces cannot be statically verified").
BEZEL_TEST(generic_record_sendable_9982,
           an_inline_array_takes_its_element_sendability_spec_30_14) {
    expectRefused(runAot(needProgram(
                      "", "    Console.WriteLine(Need<[2]Object>(1));\n")),
                  "type argument `[2]Object`", "§14.2");
}

// ... and an array of an enum is.
BEZEL_TEST(generic_record_sendable_9982,
           an_inline_array_of_a_sendable_element_is_sendable_spec_30_14) {
    expectRuns(runAot(needProgram("public enum Color Red, Green; end Color;\n",
                                  "    Console.WriteLine(Need<[2]Color>(1));\n"
                                  "    Console.WriteLine(Need<[2]Opt<int>>(2));"
                                  "\n")),
               "1\n2\n");
}

// A choice that holds a record that holds the choice has no size and is
// refused where it is declared (§9). A sendability question asked first must
// not hang or crash the compiler.
BEZEL_TEST(generic_record_sendable_9982,
           a_self_containing_choice_does_not_crash_the_compiler_spec_35_1) {
    expectRefused(
        runAot(needProgram("public choice Loop\n"
                           "  Cons(N: Loop), Nil;\n"
                           "end Loop;\n",
                           "    Console.WriteLine(Need<Loop>(1));\n")),
        "cannot recursively contain itself by value", "infinite size");
}

// stdlib §4.19: the element of a FrozenArray is a sendable value type.
BEZEL_TEST(generic_record_sendable_9982,
           a_frozen_array_element_record_is_judged_stdlib_4_19) {
    expectRefused(
        runAot(needProgram("", "    using var a := new Array<Box<Klass>>();\n"
                               "    using var f := "
                               "FrozenArray<Box<Klass>>.From(a);\n"
                               "    Console.WriteLine(f.Length);\n")),
        kFrozenElement, "4.19");
}

// ... and the array over a sendable record is sendable itself.
BEZEL_TEST(generic_record_sendable_9982,
           a_frozen_array_of_a_generic_record_is_sendable_stdlib_4_19) {
    expectRuns(runAot(needProgram(
                   "", "    Console.WriteLine(Need<FrozenArray<Box<int>>>(1));"
                       "\n")),
               "1\n");
}

// §3.6 rule 2: the element contains the generic METHOD's own parameter, so
// each instantiation of the method decides it.
BEZEL_TEST(generic_record_sendable_9982,
           a_frozen_element_containing_a_method_parameter_spec_3_6_rule_2) {
    expectRefused(
        runAot(kDecls +
               "public class C\n"
               "  public static method Freeze<T>(a: Array<Box<T>>): int\n"
               "    using var f := FrozenArray<Box<T>>.From(a);\n"
               "    return f.Length;\n"
               "  end Freeze;\n"
               "  public static method Main(): int\n"
               "    using var a := new Array<Box<Klass>>();\n"
               "    Console.WriteLine(Freeze<Klass>(a));\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n"),
        kFrozenElement, "4.19");
}

// ... through a second generic method: "through any chain of such
// declarations".
BEZEL_TEST(generic_record_sendable_9982,
           a_frozen_element_reaches_through_a_chain_spec_3_6_rule_2) {
    expectRefused(
        runAot(kDecls +
               "public class C\n"
               "  public static method Inner<T>(a: Array<T>): int\n"
               "    using var f := FrozenArray<T>.From(a);\n"
               "    return f.Length;\n"
               "  end Inner;\n"
               "  public static method Outer<U>(a: Array<Box<U>>): int\n"
               "    return Inner<Box<U>>(a);\n"
               "  end Outer;\n"
               "  public static method Main(): int\n"
               "    using var a := new Array<Box<Klass>>();\n"
               "    Console.WriteLine(Outer<Klass>(a));\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n"),
        kFrozenElement, "4.19");
}

// ... and the generic TYPE's parameter, at each instantiation of the type.
BEZEL_TEST(generic_record_sendable_9982,
           a_frozen_element_containing_a_type_parameter_spec_3_6_rule_2) {
    expectRefused(
        runAot(kDecls +
               "public class Holder<T>\n"
               "  public property F: FrozenArray<Box<T>>? := null;\n"
               "end Holder;\n"
               "public class C\n"
               "  public static method Main(): int\n"
               "    using var h := new Holder<Klass>();\n"
               "    Console.WriteLine(h.F = null);\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n"),
        kFrozenElement, "4.19");
}
