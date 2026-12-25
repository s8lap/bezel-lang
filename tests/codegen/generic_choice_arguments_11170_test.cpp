// narrow #11170 (§14.1 / §35.3 / §37.8, v0.377): a generic choice built
// under the type parameters of the enclosing body.
//
// THE RULES.
//   §14.1: a type parameter is a name of its own declaration; an instantiation
//     gives it a type there and nowhere else.
//   §35.3: a case is constructed from the arguments for its payloads.
//   §37.8, *Held while referenced*: "a runtime-managed value is not reclaimed
//     while any live location refers to it".
//
// THE DEFECT. The substitution of the choice being constructed replaced the one
// of the enclosing generic body while the arguments were lowered. For
// `choice G<T>`, `G<U>.A(a[0])` in a body over `U` binds `T` only: `a[0]`
// had no element type ("IR verification failed"), and a bare `x` was not known
// to be a `string`, so the payload took no reference to it.
//
// THE FIX. An argument whose payload is typed by a parameter that the own
// substitution mis-binds keeps the body's substitution. Its payload is then
// admitted only with a reference of its own, by the means a choice that is not
// generic has (a fresh value; the owner local; the retain of a value that
// leaves the body). Any other payload is refused with a diagnostic that names
// #11170, where it failed in the IR verifier before.
//
// THE READING SIDE. The arm of a `case` is code of the enclosing body as well,
// and the substitution of the matched choice replaced the body's there too:
// `d` was read at the wrong type, and so was a `z: T` of the body in an arm
// over `G<int>`. The guard and the arm keep the body's substitution.
//
// ORACLE. `runAotChecked` (generated-code ASan, LeakSanitizer on) for the rows
// whose owner gives the reference back; `runAotCheckedLenient` (LeakSanitizer
// off) for the rows whose value leaves the body: nothing releases the payload
// of a returned choice, without generics either (#9543).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The value leaves the body: right output, no memory error.
void expectOutput(const std::string& source, const std::string& out) {
    ranWith(bezel::test::runAotCheckedLenient(source), out);
}

// An owner gives the reference back: also no leak.
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = bezel::test::runAotChecked(source);
    ranWith(r, out);
    assertNoLeak(r);
}

// `f` is the body of class F; `run` the members of Program before Main. Main
// calls `Run(i)` 200 times and prints the last result: a string that was freed
// too early has been allocated again by then.
std::string program(const std::string& f, const std::string& run) {
    return R"(
module M;
import System;
import System.Collections.Generic;
public choice G<T>
  A(X: T),
  B(X: T, Y: T),
  None;
end G;
public choice G2<T>
  P(X: T, S: string),
  Q;
end G2;
public choice HN<T>
  H(X: T?),
  Z;
end HN;
public record Rc<T>(V: T, N: int);
public record RN<T>(I: Rc<T>?, N: int);
public class Bx<T>
  public V: T;
  public Name: string;
  public constructor(v: T, n: string)
    V := v; Name := n;
  end constructor;
end Bx;
public class F
)" + f + R"(
end F;
public class Program
)" + run + R"(
  public static method Main(): int
    var last := "";
    for var i in 0..<200 do
      last := Run(i);
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)";
}

const char* const kReadG =
    "(case c of A(a) => a + \"\", B(a, b) => a + b, None => \"n\")";

// `Run` keeps the result of `call` across a later allocation and reads it.
std::string runKeeps(const std::string& call) {
    return "  static method Run(k: int): string\n"
           "    var c := " + call + ";\n"
           "    var pad := \"p\" + k.ToString();\n"
           "    return " + kReadG + " + pad;\n"
           "  end Run;\n";
}

// `Run` owns an array of one string and passes it to `F.Mk<string>`.
std::string runWithArray(const std::string& call) {
    return "  static method Run(k: int): string\n"
           "    using var a := new Array<string>();\n"
           "    a.Add(\"q\" + k.ToString());\n"
           "    var c := " + call + ";\n"
           "    var pad := \"p\" + k.ToString();\n"
           "    return c + pad;\n"
           "  end Run;\n";
}

// `Do` disposes the array that `F.Mk<string>` read the payload from.
const char* const kDoDisposes =
    "  static method Do(k: int): G<string>\n"
    "    using var a := new Array<string>();\n"
    "    a.Add(\"q\" + k.ToString());\n"
    "    return F.Mk<string>(a);\n"
    "  end Do;\n";

// #11170, repro 1: the enclosing parameter has another name, and the value is
// returned. The retain of #10772 applies as under the name `T`. Base:
// heap-use-after-free.
BEZEL_TEST(generic_choice_arguments_11170, renamed_parameter_returned_spec_14_1) {
    expectOutput(program(
                     "  public static method Mk<U>(x: U): G<U> => G<U>.A(x);",
                     runKeeps("F.Mk<string>(\"q\" + k.ToString())")),
                 "q199p199\n");
}

// The same inside a choice built in place: the inner construction holds the
// borrow. Base: "IR verification failed", under either name.
BEZEL_TEST(generic_choice_arguments_11170, nested_choice_returned_spec_35_3) {
    expectOutput(
        program("  public static method Mk<U>(x: U): G<G<U>> =>\n"
                "    G<G<U>>.A(G<U>.A(x));",
                "  static method Run(k: int): string\n"
                "    var c := F.Mk<string>(\"q\" + k.ToString());\n"
                "    var pad := \"p\" + k.ToString();\n"
                "    return (case c of A(b) => (case b of A(a) => a + \"\", "
                "B(a, a2) => a, None => \"m\"), B(b, b2) => \"b\", "
                "None => \"n\") + pad;\n"
                "  end Run;\n"),
        "q199p199\n");
}

// Two instantiations of one body in one program: the reference is taken at
// `string` and not at `int`. Base: heap-use-after-free.
BEZEL_TEST(generic_choice_arguments_11170, two_instantiations_spec_14_1) {
    expectOutput(
        program("  public static method Mk<U>(x: U): G<U> => G<U>.A(x);",
                "  static method Run(k: int): string\n"
                "    var c := F.Mk<string>(\"q\" + k.ToString());\n"
                "    var d := F.Mk<int>(7);\n"
                "    var pad := \"p\" + k.ToString();\n"
                "    return " + std::string(kReadG) + " + (case d of A(a) => "
                "a.ToString(), B(a, b) => \"b\", None => \"n\") + pad;\n"
                "  end Run;\n"),
        "q1997p199\n");
}

// The local is the owner of its payload (#6170) in a generic body as well: it
// takes a reference to the element and gives it back at the end of its scope,
// so the element may be removed meanwhile. Base: "IR verification failed".
BEZEL_TEST(generic_choice_arguments_11170, owner_local_holds_an_element_spec_37_8) {
    expectClean(
        program("  public static method Mk<U>(a: Array<U>, z: U): string\n"
                "    var c := G<U>.A(a[0]);\n"
                "    a.Clear();\n"
                "    a.Add(z);\n"
                "    return (case c of A(e) => $\"{e}\", B(e, e2) => \"b\", "
                "None => \"n\");\n"
                "  end Mk;",
                runWithArray("F.Mk<string>(a, \"z\" + k.ToString())")),
        "q199p199\n");
}

// The same local assigned a second construction: the owner takes the new
// reference and gives the old one back. Base: "IR verification failed".
BEZEL_TEST(generic_choice_arguments_11170, owner_local_reassigned_spec_37_8) {
    expectClean(
        program("  public static method Mk<U>(a: Array<U>, z: U): string\n"
                "    var c := G<U>.A(z);\n"
                "    c := G<U>.A(a[0]);\n"
                "    a.Clear();\n"
                "    a.Add(z);\n"
                "    return (case c of A(e) => $\"{e}\", B(e, e2) => \"b\", "
                "None => \"n\");\n"
                "  end Mk;",
                runWithArray("F.Mk<string>(a, \"z\" + k.ToString())")),
        "q199p199\n");
}

// The owner path is the instantiation's, so the parameter may also be called
// `T`: there the body compiled before and the local borrowed the element.
// Base: heap-use-after-free.
BEZEL_TEST(generic_choice_arguments_11170, owner_local_same_name_spec_37_8) {
    expectClean(
        program("  public static method Mk<T>(a: Array<T>, z: T): string\n"
                "    var c := G<T>.A(a[0]);\n"
                "    a.Clear();\n"
                "    a.Add(z);\n"
                "    return (case c of A(e) => $\"{e}\", B(e, e2) => \"b\", "
                "None => \"n\");\n"
                "  end Mk;",
                runWithArray("F.Mk<string>(a, \"z\" + k.ToString())")),
        "q199p199\n");
}

// An element that is returned in the payload has no owner and no reference:
// the caller disposes the array. Refused, and the diagnostic names the issue.
// Base: "IR verification failed" with no location and no reason.
BEZEL_TEST(generic_choice_arguments_11170, borrowed_payload_that_leaves_is_refused_spec_37_8) {
    const JitResult r = bezel::test::runAot(program(
        "  public static method Mk<U>(a: Array<U>): G<U> => G<U>.A(a[0]);",
        std::string(kDoDisposes) + runKeeps("Do(k)")));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "gives it no reference of its own"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "#11170"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "IR verification failed"));
}

// The same for a choice that is built among the elements of a literal payload:
// nothing gives the element's payload a reference. Base: the compiler crashes.
BEZEL_TEST(generic_choice_arguments_11170, borrowed_payload_in_a_literal_is_refused_spec_37_8) {
    const JitResult r = bezel::test::runAot(program(
        "  public static method Mk<U>(x: U): G<[2]G<U>> =>\n"
        "    G<[2]G<U>>.A([G<U>.A(x), G<U>.None]);",
        "  static method Run(k: int): string\n"
        "    var c := F.Mk<string>(\"q\" + k.ToString());\n"
        "    return (case c of A(b) => \"a\", B(b, b2) => \"b\", "
        "None => \"n\");\n"
        "  end Run;\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "gives it no reference of its own"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "#11170"));
}

// The refusal is of the instantiation in which the payload is runtime-managed:
// the same body at `long` holds no reference at all. Base: "IR verification
// failed".
BEZEL_TEST(generic_choice_arguments_11170, same_body_at_a_value_type_spec_14_1) {
    expectClean(
        program("  public static method Mk<U>(a: Array<U>): G<U> => G<U>.A(a[0]);",
                "  static method Run(k: int): string\n"
                "    using var b := new Array<long>();\n"
                "    b.Add(7L);\n"
                "    var d := F.Mk<long>(b);\n"
                "    return (case d of A(a) => a.ToString(), B(a, b2) => \"b\", "
                "None => \"n\") + \"p\" + k.ToString();\n"
                "  end Run;\n"),
        "7p199\n");
}

// An argument of the choice that is itself generic in the body's parameter.
// The layout is the instantiation's also in the body that is shared by the
// value types. Base: "IR verification failed", under either name.
BEZEL_TEST(generic_choice_arguments_11170, generic_record_payload_spec_14_1) {
    expectClean(
        program("  public static method Mk<U>(z: U): string\n"
                "    var c := G<Rc<U>>.A(new Rc<U>(z, 1));\n"
                "    return (case c of A(d) => \"a\", B(d, d2) => \"b\", "
                "None => \"n\");\n"
                "  end Mk;",
                "  static method Run(k: int): string\n"
                "    return F.Mk<long>(199L) + \"p\" + k.ToString();\n"
                "  end Run;\n"),
        "ap199\n");
}

// A payload that is a record with a nullable record inside holds the string as
// well, although the record is not a runtime-managed value itself. Base: "IR
// verification failed"; with the substitution alone: heap-use-after-free.
BEZEL_TEST(generic_choice_arguments_11170, nullable_component_that_leaves_is_refused_spec_37_8) {
    const JitResult r = bezel::test::runAot(program(
        "  public static method Mk<U>(a: Array<U>): G<RN<U>> =>\n"
        "    G<RN<U>>.A(new RN<U>(new Rc<U>(a[0], 1), 2));",
        "  static method Do(k: int): G<RN<string>>\n"
        "    using var a := new Array<string>();\n"
        "    a.Add(\"q\" + k.ToString());\n"
        "    return F.Mk<string>(a);\n"
        "  end Do;\n"
        "  static method Run(k: int): string\n"
        "    var c := Do(k);\n"
        "    var pad := \"p\" + k.ToString();\n"
        "    return (case c of A(r) => (if r.I <> null then r.I!.V else \"x\"), "
        "B(r, r2) => \"b\", None => \"n\") + pad;\n"
        "  end Run;\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "gives it no reference of its own"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "#11170"));
}

// The bare name of a field is not a local: its owner, the object, may die
// before the choice does. Base: "IR verification failed".
BEZEL_TEST(generic_choice_arguments_11170, field_payload_that_leaves_is_refused_spec_37_8) {
    std::string source = program(
        "  public static method Do(k: int): G<string>\n"
        "    using var o := new K<string>(\"q\" + k.ToString());\n"
        "    return o.Wrap();\n"
        "  end Do;",
        runKeeps("F.Do(k)"));
    source.insert(source.find("public class F\n"),
                  "public class K<U>\n"
                  "  public V: U;\n"
                  "  public constructor(v: U)\n"
                  "    V := v;\n"
                  "  end constructor;\n"
                  "  public method Wrap(): G<U> => G<U>.A(V);\n"
                  "end K;\n");
    const JitResult r = bezel::test::runAot(source);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "gives it no reference of its own"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "#11170"));
}

// The reading side, under another parameter name: `d.V` is a `double` and
// `d.N` lies behind it. Base: "IR verification failed"; with the construction
// alone: another number.
BEZEL_TEST(generic_choice_arguments_11170, matched_payload_renamed_parameter_spec_14_1) {
    expectClean(
        program("  public static method Show<U>(z: U): string\n"
                "    var c := G<Rc<U>>.A(new Rc<U>(z, 9));\n"
                "    return (case c of A(d) when d.N = 9 => $\"{d.V}:{d.N}:{z}\", "
                "_ => \"n\");\n"
                "  end Show;",
                "  static method Run(k: int): string => F.Show<double>(2.5);\n"),
        "2.5:9:2.5\n");
}

// A pattern inside a pattern, under the choice's own parameter name: `d` is
// an `Rc<T>` of the body's `T`, not of the payload's. Base: "IR verification
// failed"; with the construction alone: stack-buffer-overflow.
BEZEL_TEST(generic_choice_arguments_11170, nested_pattern_same_name_spec_14_1) {
    expectClean(
        program("  public static method Show<T>(z: T): string\n"
                "    var c := G<G<Rc<T>>>.A(G<Rc<T>>.A(new Rc<T>(z, 9)));\n"
                "    return (case c of A(A(d)) => $\"{d.V}:{d.N}\", "
                "_ => \"n\");\n"
                "  end Show;",
                "  static method Run(k: int): string => "
                "F.Show<long>(8589934593L);\n"),
        "8589934593:9\n");
}

// The same, where the nested slot reads its type. A typed binding is a type
// test: without the scrutinee's type at the instantiation it did not match
// (base: ":n"). In the template body, which is lowered too, a nested type is
// resolved already: to substitute it again made `HN<HN<..>>` without end
// (stack overflow of the compiler).
BEZEL_TEST(generic_choice_arguments_11170, nested_pattern_slot_types_same_name_spec_14_1) {
    expectClean(
        program("  public static method Show<T>(z: T): string\n"
                "    var h := HN<T>.H(z);\n"
                "    var c := G<HN<T>>.A(h);\n"
                "    var r := \"\";\n"
                "    case c of\n"
                "      A(H(x)) => r := $\"{x!}\",\n"
                "      _ => r := \"n\"\n"
                "    end case;\n"
                "    var i := G<T>.A(z);\n"
                "    var d := G<G<T>>.A(i);\n"
                "    return r + (case d of A(A(var v: T)) => $\":{v}\", "
                "_ => \":n\");\n"
                "  end Show;",
                "  static method Run(k: int): string => "
                "F.Show<long>(8589934593L);\n"),
        "8589934593:8589934593\n");
}

// The matched choice has nothing to do with the body's `T`: an arm over
// `G<int>` read `z` as an `int`. Base: prints another text.
BEZEL_TEST(generic_choice_arguments_11170, body_value_in_an_arm_over_a_closed_choice_spec_14_1) {
    expectClean(
        program("  public static method Show<T>(z: T): string\n"
                "    var c := G<int>.A(9);\n"
                "    return (case c of A(d) => $\"{z}{d}\", _ => \"n\");\n"
                "  end Show;",
                "  static method Run(k: int): string => "
                "F.Show<string>(\"q\" + k.ToString());\n"),
        "q1999\n");
}

// CONTROL 1 (green on the base). A construction that agrees with the body's
// substitution is lowered as before: its payload borrows the element while it
// is read in place, and nothing is retained or refused. Red under "every
// borrowed payload of a generic construction takes a reference" (the string
// leaks, 200 allocations) and under "every payload without a reference of its
// own is refused".
BEZEL_TEST(generic_choice_arguments_11170, control_agreeing_substitution_borrows_spec_35_3) {
    expectClean(
        program("  static method Show<T>(c: G<T>): string\n"
                "    return (case c of A(a) => $\"{a}\", B(a, b) => "
                "$\"{a}{b}\", None => \"n\");\n"
                "  end Show;\n"
                "  public static method Mk<T>(a: Array<T>): string =>\n"
                "    Show<T>(G<T>.A(a[0]));",
                runWithArray("F.Mk<string>(a)")),
        "q199p199\n");
}

// CONTROL 2 (green on the base). A payload whose type does not come from the
// body's parameters keeps the choice's own substitution, in a construction
// whose other payload does not: `b.Name` is read as before. Red under "all
// arguments of such a construction are new, so each needs a reference of its
// own" (refused).
BEZEL_TEST(generic_choice_arguments_11170, control_closed_payload_is_not_new_spec_35_3) {
    expectClean(
        program("  public static method Mk<U>(x: U, b: Bx<int>): Result<U, string> =>\n"
                "    Result<U, string>.Error(b.Name);",
                "  static method Run(k: int): string\n"
                "    using var b := new Bx<int>(1, \"m\" + k.ToString());\n"
                "    var c := F.Mk<string>(\"q\" + k.ToString(), b);\n"
                "    var pad := \"p\" + k.ToString();\n"
                "    return (case c of Ok(a) => a + \"\", Error(e) => e + \"\") "
                "+ pad;\n"
                "  end Run;\n"),
        "m199p199\n");
}

}  // namespace
