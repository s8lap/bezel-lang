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
