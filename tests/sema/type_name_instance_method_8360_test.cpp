// Spec-derived regression test for issue #8360.
//
// SPEC §26.5 rule 2 (v0.361): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited — a type parameter's static members being
// those its constraints supply (§11.8) — and a call or read `T.M` that none
// of them supplies names no member and is the same compile error: an instance
// method of the name does not supply it, there being no receiver, and an
// extension does not, extensions having no static-invocation form (rule 4).
// The type-qualified references §27.6 forms over an instance property or an
// extension method (`string.Length`, `IEnumerable<int>.Count`) are
// formations, not such accesses, and are unaffected."
//
// SPEC §27.6 *No unbound instance-method reference* (v0.361): "A type-qualified
// `T.M` reaches what §26.5 rule 2 lets a type name reach — a nested type, an
// enum constant, a static member — or is the type-qualified formation above
// over an instance property or an extension method (`string.Length`,
// `IEnumerable<int>.Count`), the unbound references of this section; over an
// instance METHOD of `T` it names no member, there being no receiver, and is
// §26.5's compile error at the name — `var f := Array<int>.Sort;` and
// `Array<int>.Sort(a)` alike. Where `T` declares both a static member and an
// instance method named `M`, `T.M` therefore reads the static member. A
// function taking the receiver is written as a lambda, `lambda(t: T) =>
// t.M(...)`, or as a bound reference over a receiver in hand."
//
// THE DEFECT (silent acceptance): an INSTANCE METHOD reached through a TYPE
// NAME compiled with NO diagnostic. MEASURED on the base r30-c1 (`8a522691e`)
// with `bezelc -c`, every program below compiled with exit 0 and no
// diagnostic — the class spelling `K.Foo()`, the interface spelling
// `I.Foo()`, the alias spellings `IA.Dispose()` and `IA.DisposeAsync()`, and
// the method-reference spelling `Box.Get` (which reached codegen and SEGV'd
// on a null address — issue #8360's third comment).
//
// The sibling kinds of the same rule are already refused: the instance FIELD
// through a type name (#9915), the instance PROPERTY through a type name
// (#9870's write, #9811's read) and the built-in heads' instance property
// (#9541). This file is the instance METHOD.
//
// Every RAISE row below is RED on the pre-fix compiler (the program COMPILED)
// and GREEN with the fix (rejected with the specific diagnostic). The one
// boundary control is the STATIC method through the same type name — the
// admitting twin §26.5 rule 2's own list reaches — which must keep compiling
// AND running.
//
// FIX-FORWARD 1 (this lane): the check above read ONE member — the FIRST
// same-name member the lookup found — so a type that declares an INSTANCE
// overload and a STATIC overload of the same name had its type-qualified
// accesses REFUSED when the instance overload was declared first, although
// §27.6 says "Where `T` declares both a static member and an instance method
// named `M`, `T.M` therefore reads the static member". The check now reads
// the WHOLE overload set: it refuses only when NO overload of the name is
// static (§26.5 rule 2's "a call or read `T.M` that none of them supplies
// names no member"), and the type-qualified access resolves to the STATIC
// member (§26.5 rule 2's own list — "the type's nested types, enum constants
// and static members"), so the ordinary §22.6 resolution ranks the STATIC
// overloads only.
//
// The rows below carry both halves: the three that RUN (the mixed overload
// set read through a type name — the call, the method reference and the
// constructed generic head) and the two that are REFUSED (the mixed overload
// set whose argument or target function type fits the INSTANCE overload:
// there is no receiver for it, so the resolution reports the static overload
// that does not fit).
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// One program shape: the declarations under test, then a `Main` whose body is
// the statement under test.
const char* kProgram =
    "module M;\n"
    "%s\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The issue's own declarations, one per shape.
const char* kClassDecls =
    "public class K\n"
    "  public method Foo()\n"
    "    Console.WriteLine(\"hi\");\n"
    "  end Foo;\n"
    "end K;";

const char* kInterfaceDecls =
    "public interface I\n"
    "  method Foo();\n"
    "end I;";

const char* kAliasDisposeDecls =
    "public interface I\n"
    "  method Dispose();\n"
    "end I;\n"
    "type IA := I;";

const char* kAliasDisposeAsyncDecls =
    "public interface I\n"
    "  method DisposeAsync();\n"
    "end I;\n"
    "type IA := I;";

const char* kMethodRefDecls =
    "public class Box\n"
    "  public method Get(): int => 7;\n"
    "end Box;";

const char* kGenericDecls =
    "public class G<T>\n"
    "  public method Get(): int => 7;\n"
    "end G;";

// The STATIC-method twin of the same shape: §26.5 rule 2's own list reaches
// "static members", so `K.S()` keeps compiling — and the program RUNS.
const char* kStaticProgram =
    "module M;\n"
    "public class K\n"
    "  public static method S(): int => 7;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      sum := sum + K.S();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The MIXED overload set §27.6 reads the STATIC member of: a type that
// declares an INSTANCE overload and a STATIC overload of the SAME name.
// §27.6 *No unbound instance-method reference* (v0.361), verbatim: "Where
// `T` declares both a static member and an instance method named `M`, `T.M`
// therefore reads the static member." — the sentence carries NO declaration-
// order clause, so the INSTANCE overload is declared FIRST here (the order
// that a first-overload lookup reads as the instance method).
//
// The three programs below are the three spellings the type-name check reads:
// the CALL, the METHOD REFERENCE (§27.6's own `var f := Array<int>.Sort;`
// spelling) and the CONSTRUCTED GENERIC HEAD. Each calls the STATIC
// overload 200 times, so the value is on stdout (2400 / 20200 / 20800 are
// all > 255, so none of them can be an exit code — §33.3's 8-bit
// truncation) and the loop carries the leak check.
const char* kMixedCallProgram =
    "module M;\n"
    "public class K\n"
    "  public method F(s: string): int => s.Length;\n"
    "  public static method F(x: int): int => x + 10;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      sum := sum + K.F(2);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

const char* kMixedMethodRefProgram =
    "module M;\n"
    "public class K\n"
    "  public method F(s: string): int => s.Length;\n"
    "  public static method F(x: int): int => x + 100;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var f: (int) -> int := K.F;\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      sum := sum + f(1);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

const char* kMixedGenericHeadProgram =
    "module M;\n"
    "public class Box<T>\n"
    "  public method F(s: string): int => s.Length;\n"
    "  public static method F(x: int): int => x + 100;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      sum := sum + Box<int>.F(4);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The MIXED overload set seen from the other side: the ARGUMENT (or the
// reference's TARGET FUNCTION TYPE) fits the INSTANCE overload, not the
// static one.
//
// §26.5 rule 2 (v0.361): "Through a type name (§2.7 rule 1) the chain resolves
// against the type's nested types, enum constants and static members" — the
// INSTANCE overload of the name is not a candidate of a type-qualified access
// at all, so the ordinary §22.6 resolution reports the STATIC overload that
// does not fit (§5.1) instead of dispatching an instance method that has no
// receiver.
//
// The static overload is declared FIRST in both programs: that is the order
// in which the type-name check did not fire, so these two programs were
// ADMITTED (and mis-dispatched) by the compiler this fix-forward repairs.
const char* kMixedInstanceArgumentProgram =
    "module M;\n"
    "public class K\n"
    "  public static method F(x: int): int => x + 10;\n"
    "  public method F(s: string): int => s.Length;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(K.F(\"abc\"));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

const char* kMixedInstanceTargetRefProgram =
    "module M;\n"
    "public class K\n"
    "  public static method F(x: int): int => x + 100;\n"
    "  public method F(s: string): int => s.Length;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var f: (string) -> int := K.F;\n"
    "    Console.WriteLine(f(\"abc\"));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string program(const char* decls, const char* stmt) {
    std::string out(kProgram);
    const std::string declNeedle = "%s";
    std::size_t at = out.find(declNeedle);
    if (at != std::string::npos)
        out.replace(at, declNeedle.size(), decls);
    const std::string stmtNeedle = "%s";
    at = out.find(stmtNeedle);
    if (at != std::string::npos)
        out.replace(at, stmtNeedle.size(), stmt);
    return out;
}

// Every diagnostic's text, one per line — the input the leak census reads.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location — not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
bool rejectedWith(const char* decls, const char* stmt,
                  const std::vector<std::string>& needles) {
    JitResult r = runAot(program(decls, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const auto& n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

// The same, for a WHOLE program (the rows whose body is not one statement).
bool rejectedProgram(const char* src,
                     const std::vector<std::string>& needles) {
    JitResult r = runAot(src);
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const auto& n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

}  // namespace

// §26.5 rule 2 / §27.6 (v0.361), the issue's repro: the CALL of an instance
// method through a CLASS type name. The base compiled it with no diagnostic.
//
// The needles: the access as named, the member kind, §26.5 rule 2 and §27.6
// (the formation that does NOT apply to a method).
BEZEL_TEST(sema_type_name_instance_method_8360,
           class_type_name_instance_method_call_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kClassDecls, "    K.Foo();\n",
        {"cannot access `K.Foo` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// §26.5 rule 2 / §27.6 (v0.361): the same call through an INTERFACE type
// name. The base compiled it with no diagnostic.
BEZEL_TEST(sema_type_name_instance_method_8360,
           interface_type_name_instance_method_call_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kInterfaceDecls, "    I.Foo();\n",
        {"cannot access `I.Foo` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// §26.5 rule 2 / §27.6 (v0.361) / §8.7: the issue's `IA.Dispose()` spelling
// — a TYPE ALIAS of an interface that DECLARES `method Dispose();`. §8.7
// makes `Dispose()` a member of such an interface's INSTANCE surface, so the
// type name does not supply it. The base compiled it with no diagnostic.
BEZEL_TEST(sema_type_name_instance_method_8360,
           interface_alias_dispose_call_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kAliasDisposeDecls, "    IA.Dispose();\n",
        {"cannot access `I.Dispose` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// §26.5 rule 2 / §27.6 (v0.361) / §28.12: the issue's `IA.DisposeAsync()`
// spelling — a TYPE ALIAS of an interface that DECLARES
// `method DisposeAsync();`. The base compiled it with no diagnostic.
BEZEL_TEST(sema_type_name_instance_method_8360,
           interface_alias_dispose_async_call_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kAliasDisposeAsyncDecls, "    IA.DisposeAsync();\n",
        {"cannot access `I.DisposeAsync` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// §27.6 *No unbound instance-method reference* (v0.361): the READ spelling —
// a type-qualified reference to an instance method used as a method
// reference (`Box.Get`). §27.6 names this spelling first: "var f :=
// Array<int>.Sort; and Array<int>.Sort(a) alike". The base compiled it and
// the reference SEGV'd on a null address at run time (issue #8360's third
// comment).
BEZEL_TEST(sema_type_name_instance_method_8360,
           type_qualified_method_reference_rejected_spec_27_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kMethodRefDecls, "    var f := Box.Get;\n",
        {"cannot access `Box.Get` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// §26.5 rule 2 / §27.6 (v0.361): the CONSTRUCTED GENERIC HEAD (`G<int>`)
// names a type to receive just as `G` does — §27.6's own example is
// `Array<int>.Sort`. The base compiled it with no diagnostic.
BEZEL_TEST(sema_type_name_instance_method_8360,
           constructed_generic_head_instance_method_call_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kGenericDecls, "    G<int>.Get();\n",
        {"cannot access `G.Get` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// BOUNDARY CONTROL (the suite's one): the STATIC method through the same
// type name is the admitting twin — §26.5 rule 2's own list reaches "static
// members" — so it must keep compiling AND running. RED under a plausible
// wrong fix: one that rejects every METHOD reached through a type name (the
// static flag ignored), or one that rejects the type-name access instead of
// only the instance-method one.
//
// The program calls the static method 200 times, so the row also carries the
// loop the leak check needs: the value is on stdout (1400 > 255, so it
// cannot be an exit code — §33.3's 8-bit truncation) and the exit code is 0.
BEZEL_TEST(sema_type_name_instance_method_8360,
           static_method_through_type_name_stays_admitted_spec_26_5) {
    JitResult r = runAotChecked(kStaticProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    // LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

// The MIXED overload set — a type that declares an INSTANCE overload and a
// STATIC overload of the SAME name — read through the TYPE NAME.
//
// §27.6 *No unbound instance-method reference* (v0.361), verbatim: "Where
// `T` declares both a static member and an instance method named `M`, `T.M`
// therefore reads the static member."
//
// The three rows below are the three spellings of that sentence, and each is
// RED on the compiler this fix-forward repairs (the program was REFUSED
// there, because the type-name check read the FIRST-declared overload — the
// instance one — and declared the name unsupplied) and GREEN with the fix
// (the program compiles, RUNS, and prints the STATIC overload's value).
//
// The INSTANCE overload is declared FIRST in every program: §27.6's sentence
// carries no declaration-order clause, so the verdict must not depend on the
// order the two overloads are written in.
BEZEL_TEST(sema_type_name_instance_method_8360,
           mixed_overload_call_reads_the_static_member_spec_27_6) {
    JitResult r = runAotChecked(kMixedCallProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 calls of the STATIC `F(x: int) => x + 10` at the argument 2.
    BEZEL_EXPECT_EQ(r.stdoutText, "2400\n");
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

// §27.6 (v0.361): the same sentence in its METHOD-REFERENCE spelling —
// `var f: (int) -> int := K.F;`, the shape §27.6 names ("`var f :=
// Array<int>.Sort;` and `Array<int>.Sort(a)` alike"). The reference is
// resolved by the TARGET FUNCTION TYPE (§27.6: "When the named method (or
// property) is overloaded, the reference is resolved using the target
// function type at the use site"), and `(int) -> int` is the STATIC
// overload's signature.
BEZEL_TEST(sema_type_name_instance_method_8360,
           mixed_overload_method_reference_reads_the_static_member_spec_27_6) {
    JitResult r = runAotChecked(kMixedMethodRefProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 calls of the STATIC `F(x: int) => x + 100` at the argument 1.
    BEZEL_EXPECT_EQ(r.stdoutText, "20200\n");
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

// §27.6 (v0.361): the same sentence over the CONSTRUCTED GENERIC HEAD —
// `Box<int>.F(4)`, the spelling §27.6's own example has
// (`Array<int>.Sort`). The head names a type to receive just as `Box` does
// (#9884), so the same sentence reads its static member.
BEZEL_TEST(sema_type_name_instance_method_8360,
           mixed_overload_generic_head_reads_the_static_member_spec_27_6) {
    JitResult r = runAotChecked(kMixedGenericHeadProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 calls of the STATIC `F(x: int) => x + 100` at the argument 4.
    BEZEL_EXPECT_EQ(r.stdoutText, "20800\n");
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

// §26.5 rule 2 (v0.361): the MIXED overload set, with an argument that fits
// the INSTANCE overload.
//
// §26.5 rule 2's own list is what a type name reaches — "the type's nested
// types, enum constants and static members" — so the instance overload is not
// a candidate of a type-qualified call, and the ordinary §22.6 resolution
// reports the STATIC overload that does not fit.
//
// RED on the compiler this fix-forward repairs: the program COMPILED there,
// and the call lowered to NOTHING (stdlib §2.1's #3079 warning) — a
// silently wrong program, not a diagnostic.
BEZEL_TEST(sema_type_name_instance_method_8360,
           mixed_overload_instance_argument_is_rejected_spec_27_6) {
    BEZEL_EXPECT_TRUE(rejectedProgram(
        kMixedInstanceArgumentProgram,
        {"is not implicitly convertible to the target type", "5.1"}));
}

// §27.6 (v0.361): the METHOD-REFERENCE spelling of the same — a target
// function type that fits the INSTANCE overload.
//
// §27.6 resolves a method reference by the target function type ("When the
// named method (or property) is overloaded, the reference is resolved using
// the target function type at the use site"), but §26.5 rule 2's list is what
// the type name reaches, so the candidates of this reference are the STATIC
// overloads only — and the instance one is not among them.
//
// RED on the compiler this fix-forward repairs: the program COMPILED there
// and the reference SEGV'd on a null address at run time (the shape issue
// #8360's third comment reports, one overload set further on).
BEZEL_TEST(sema_type_name_instance_method_8360,
           mixed_overload_instance_target_reference_is_rejected_spec_27_6) {
    BEZEL_EXPECT_TRUE(rejectedProgram(
        kMixedInstanceTargetRefProgram,
        {"is not implicitly convertible to the target type", "5.1"}));
}
