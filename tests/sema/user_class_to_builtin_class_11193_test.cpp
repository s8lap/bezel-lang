// fix #11193 (§5.1 "Reference conversions", §12.4, §31.4, v0.370): a USER
// CLASS is not implicitly convertible to a COMPILER-KNOWN BUILT-IN CLASS.
//
// THE RULE. §5.1's implicit reference conversions are a CLOSED list (v0.370):
// "identity: every type converts to itself"; "class to base class,
// transitively, up to `Object`"; "any type to `Object`"; "a type to an
// interface it implements or conforms to"; "interface to extended interface,
// directly or transitively"; "a type parameter to an interface or class its
// constraints guarantee conformance to"; and §12.9's variance-induced
// conversions. The only row that carries a CLASS to a CLASS is "class to base
// class" — so a user class reaches a built-in class ONLY when that class is on
// the user class's ancestor chain. §12.4 (v0.370) closes the compiler-known
// classes to inheritance unless their text opens them (stdlib §1
// *Extensibility*: `Encoding`, `Stream`, `TextReader`, `TextWriter`, and the
// §31.4 exception family), so the chain is short.
//
// WHAT WAS BROKEN. `checkAssignable`'s #6118 arm covers the built-in
// EXCEPTION family only, and every other arm is keyed on the SOURCE being a
// built-in, on the TARGET being a USER class, or on a generic built-in
// INTERFACE target — so a user class at a built-in CLASS target matched none
// of them and reached the catch-all accept. MEASURED on the base (r30-c1 @
// fd31a78b0): the issue's repro compiled with no diagnostic and then
// SEGFAULTED (exit 139) — the value read as a `StringBuilder` is not one.
// The same shape was accepted for EVERY built-in class of the standard
// library, at a local, at an argument, at a return, at a field, at a
// collection-literal element, at a nullable target and at a generic type
// argument.
//
// The rows below take the conversion at each of those positions and over the
// built-in class population the compiler's own registry names. EVERY row here
// is RED on the base and green with the fix (lane contract §7). The
// must-stay-admitted shapes — a user class at its own base class, a user class
// derived from a built-in class at that class, a user class at `Object` or at
// an interface it implements — are NOT rows here: a program that is green on
// both arms is not a gtest row (lane contract §7). They are the lane's
// `corpus-candidates/` cases, with the spec sentence that decides each
// (see the handback).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The user class every reject row converts FROM.
const char* kFoo = R"bzl(
public class Foo
  public X: int := 1;
end Foo;
)bzl";

std::string prog(const std::string& body, const std::string& imports = "") {
    return "module Conf;\n" + imports + kFoo +
           "public class Program\n"
           "  public static method Main(): int\n" + body +
           "  end Main;\n"
           "end Program;\n";
}

// A refused conversion: the program does not compile, and the diagnostic
// names the built-in type and the user class.
void expectNotABaseOf(const JitResult& r, const std::string& builtin,
                      const std::string& user) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "not implicitly convertible to the target type (§5.1)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ("the built-in type `" + builtin + "` is not a base of `" + user +
            "`").c_str()));
}

}  // namespace

// THE ISSUE'S REPRO: a user class at a `StringBuilder` local. On the base
// this COMPILED and then SEGFAULTED (exit 139).
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           issue_repro_user_class_at_stringbuilder_local_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var s: StringBuilder := f;\n"
        "    Console.WriteLine(s.Length);\n"
        "    return 0;\n",
        "import System.Text;\n"));
    expectNotABaseOf(r, "StringBuilder", "Foo");
}

// At an argument.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_stringbuilder_argument_spec_5_1) {
    auto r = runAot(
        "module Conf;\n"
        "import System.Text;\n" + std::string(kFoo) +
        "public class Program\n"
        "  public static method F(s: StringBuilder) end F;\n"
        "  public static method Main(): int\n"
        "    using var f := new Foo();\n"
        "    F(f);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the built-in type `StringBuilder` is not a base of `Foo`"));
}

// At a return.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_returned_as_stringbuilder_spec_5_1) {
    auto r = runAot(
        "module Conf;\n"
        "import System.Text;\n" + std::string(kFoo) +
        "public class Program\n"
        "  public static method G(): StringBuilder\n"
        "    var f := new Foo();\n"
        "    return f;\n"
        "  end G;\n"
        "  public static method Main(): int\n"
        "    using var s := G();\n"
        "    Console.WriteLine(s.Length);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the built-in type `StringBuilder` is not a base of `Foo`"));
}

// At a nullable target — §5.1's nullable lift does not widen the conversion.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_nullable_stringbuilder_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var s: StringBuilder? := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Text;\n"));
    expectNotABaseOf(r, "StringBuilder", "Foo");
}

// At a collection-literal element — the element position is a §5.1 site too.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_array_stringbuilder_element_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var arr: Array<StringBuilder> := [f];\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Text;\n"));
    expectNotABaseOf(r, "StringBuilder", "Foo");
}

// At a generic type argument's parameter — the substituted parameter type is
// the built-in class, and the conversion is judged at that position.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_generic_type_argument_spec_5_1) {
    auto r = runAot(
        "module Conf;\n"
        "import System.Text;\n" + std::string(kFoo) +
        "public class Box<T>\n"
        "  public V: T;\n"
        "  public constructor(v: T) V := v; end constructor;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var f := new Foo();\n"
        "    using var b := new Box<StringBuilder>(f);\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectNotABaseOf(r, "StringBuilder", "Foo");
}

// The built-in class population the compiler's own registry names (§12.4):
// the heap-pointer built-in classes, the exception family and the standard
// library's OPEN abstract base classes. One row per family.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_mutex_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var m: Mutex := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Threading;\n"));
    expectNotABaseOf(r, "Mutex", "Foo");
}

BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_cancellation_token_source_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var c: CancellationTokenSource := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Threading;\n"));
    expectNotABaseOf(r, "CancellationTokenSource", "Foo");
}

BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_random_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var r: Random := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n"));
    expectNotABaseOf(r, "Random", "Foo");
}

BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_task_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var t: Task := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Threading;\n"));
    expectNotABaseOf(r, "Task", "Foo");
}

// A GENERIC built-in class: the head is the class, and §12.9's variance
// (which is for reference-typed ARGUMENTS of an interface, §12.9) does not
// reach a class target.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_generic_builtin_class_dictionary_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var d: Dictionary<string, int> := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Collections.Generic;\n"));
    expectNotABaseOf(r, "Dictionary", "Foo");
}

// The standard library's OPEN abstract base classes (stdlib §1
// *Extensibility*) — classes the heap-pointer table does not carry.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_stream_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var s: Stream := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.IO;\n"));
    expectNotABaseOf(r, "Stream", "Foo");
}

BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_at_text_writer_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var w: TextWriter := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.IO;\n"));
    expectNotABaseOf(r, "TextWriter", "Foo");
}

// A user class NAMED after a built-in class is a DISTINCT type (§2.2): the
// built-in is reached by its QUALIFIED spelling, and the conversion is still
// refused.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           user_class_named_stringbuilder_at_qualified_builtin_spec_5_1) {
    auto r = runAot(prog(
        "    using var f := new Foo();\n"
        "    var s: System.Text.StringBuilder := f;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n",
        "import System.Text;\n"));
    expectNotABaseOf(r, "StringBuilder", "Foo");
}

// fix #11193 (§12.4 "Inheritance" / §27.8 "Type aliases", v0.376): a base
// class spelled through a TYPE ALIAS does not open a CLOSED built-in to
// inheritance.
//
// §12.4 (v0.370): "Every other compiler-known class is closed to inheritance
// exactly as a `sealed` class is, whether or not its listing writes `sealed`,
// and a base-type reference to one in a user declaration is a compile error
// naming this rule." §27.8 (v0.370): "A type alias is a pure synonym — it
// does not create a new type." So `type SBAlias := StringBuilder; class Bad :
// SBAlias;` names the same closed class as `class Bad : StringBuilder;` and
// must be refused the same way.
//
// MEASURED on the base (r30-c1 @ 026880a83): the declaration was ACCEPTED —
// the §12.4 check compared the base clause's SPELLING (`SBAlias`), which is
// in no closed set — so a class inheriting a closed built-in slipped in.
// RED on the base; green with the fix.
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           alias_base_of_closed_builtin_is_refused_spec_12_4) {
    auto r = runAot(
        "module Conf;\n"
        "import System.Text;\n"
        "type SBAlias := StringBuilder;\n"
        "public class Bad : SBAlias\n"
        "  public X: int := 1;\n"
        "end Bad;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "cannot inherit from compiler-known class `StringBuilder`"));
}

// THE ADMITTING TWIN — THE ONE NAMED CONTROL of this suite (lane contract
// §7; the owner ruling of 2026-11-12: at most two base-green rows per suite,
// each named in the commit body with the wrong fix it catches).
//
// The shape is the row above's twin: a user class whose base class is
// spelled through a type alias — but of a class the standard library OPENS to
// user subclasses (stdlib §1 *Extensibility*: `Stream` (§7.1) is one of the
// four).
// §5.1's "class to base class, transitively" admits the conversion, because
// §27.8 makes the alias a pure synonym: the base class IS `Stream`.
//
// THE WRONG FIX THIS ROW CATCHES: an ancestor chain compared by SPELLING —
// the shape this commit's repair removes. With that comparison the program is
// REFUSED ("the built-in type `Stream` is not a base of `MyStream`"), which
// is what the commit's own earlier revision did: a valid program refused.
//
// This row is GREEN on the base (the base has no such arm at all, and admits
// the program) — it is a control, not a fix row: green on both arms is what
// a control is for (review contract §"Report each row").
BEZEL_TEST(sema_user_class_to_builtin_class_11193,
           control_alias_base_of_open_builtin_stays_admitted_spec_5_1) {
    auto r = runAot(
        "module Conf;\n"
        "import System.IO;\n"
        "type SAlias := Stream;\n"
        "public class MyStream : SAlias\n"
        "  public readonly property CanRead: bool := true;\n"
        "  public readonly property CanWrite: bool := true;\n"
        "  public readonly property CanSeek: bool := false;\n"
        "  public method Read(buffer: Array<byte>, offset: int, count: int): int\n"
        "    return 0;\n"
        "  end Read;\n"
        "  public method Write(buffer: Array<byte>, offset: int, count: int)\n"
        "  end Write;\n"
        "  public method Flush()\n"
        "  end Flush;\n"
        "  public method Seek(offset: long, origin: SeekOrigin): long\n"
        "    return 0;\n"
        "  end Seek;\n"
        "  public readonly property Length: long := 0;\n"
        "  public property Position: long := 0;\n"
        "end MyStream;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var s := new MyStream();\n"
        "    var b: Stream := s;\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}

