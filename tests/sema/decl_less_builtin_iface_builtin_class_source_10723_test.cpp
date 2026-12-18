// Regression tests for issue #10723 — a DECLARATION-LESS BUILT-IN CLASS
// source (`Object`, `StringBuilder`, `Random`, `Counter<K>`, `EventSource<T>`,
// …) was ADMITTED at a DECLARATION-LESS BUILT-IN INTERFACE target
// (`IEnumerable<int>`, `ISerializer`, …), and the program then SEGFAULTED
// (exit 139, core dumped) on the first member call through that interface.
//
// THE SPEC.
//
//   * §5.1 (v0.361) lists the implicit reference conversions; the row that
//     reaches an interface is "a type to an interface it implements or
//     conforms to".
//   * §14.2 (v0.361) *Interface conformance* rule 1 decides the conformance:
//     "T is a class that lists I (or any interface extending I) in its
//     inheritance clause, that inherits from a class which conforms to I, or
//     that conforms implicitly — every class conforms to `IDisposable` without
//     listing it (§28.2)".
//   * §8.1 (v0.361) declares `Object` a class whose inheritance clause lists
//     NO interface, so it conforms to nothing but `IDisposable`.
//   * stdlib §9.6 (v0.361) declares `public class String: IEnumerable<char>,
//     IComparable<string>, IEquatable<string>`; stdlib §4.20 declares
//     `public class Counter<K>: IEnumerable<DictionaryEntry<K, int>>`; stdlib
//     §6.5 declares `public class EventSource<T>: IEvent<T>`; stdlib §2.15
//     declares `public class BinarySerializer: ISerializer`.
//
// THE DEFECT. A built-in class has NO user declaration, so §14.2 rule 1 reads
// the STANDARD LIBRARY's declaration of it — and the house's own §14.2
// predicate for a declaration-less built-in interface
// (`candidateConformsToDeclLessBuiltinIface`, sema/TypeBoundConformance.hpp)
// had NO answer for a built-in CLASS source: it DEFERRED, and a deferral
// refuses nothing. So a class that conforms to NOTHING at the target interface
// was ADMITTED, with no diagnostic at all, and the program then faulted at the
// first member call — a NULL dispatch on a receiver whose interface table is
// empty.
//
// MEASURED on the base (r30-c1): the issue's repro (`var x: IEnumerable<int>
// := new Object();`) COMPILES, rc=0, with no diagnostic, and the binary dies
// with exit 139 (core dumped). The same shape was admitted for `StringBuilder`
// and `Random`, at `IEnumerable<int>` / `IEnumerator<int>` /
// `IAsyncEnumerable<int>` / `IReadOnlyList<int>` / `IList<int>` /
// `IReadOnlyCollection<int>` / `ISerializer` / `IDeserializer` /
// `ISerializable` / `IDeserializable`, and for `Counter<int>` at
// `IEnumerable<int>` (an INSTANTIATION mismatch) and `EventSource<int>` at
// `IEnumerable<int>` (a HEAD mismatch).
//
// THE FIX. The §5.1 conversion site asks the house's own §14.2 predicate —
// the same predicate the type-naming site and the type-argument call site
// read — and the predicate now answers for a built-in CLASS source from the
// standard library's own declarations (the §26.5 table, sema/
// BuiltinInterfaceAncestors.hpp). The refusal carries the §5.1 wording the
// ORDINARY (user-interface) path reports for the same class, so the two paths
// cannot drift.
//
// THE ROWS. Every refusal row below is RED on the base: the base ADMITS the
// program and the binary SEGFAULTS, so `ran` is true there and the refusal
// assertions fail. `r.ran == false` IS the runtime shape: the program must
// never run, because running it is what faults. Each row also pins the
// diagnostic's TEXT and a real source location — `failedAtCompileTimeWithRealLocation`
// alone is satisfied by a crash.
//
// THE TWO BOUNDARY CONTROLS (the only rows that are GREEN on the base) are
// named in the COMMIT BODY, each with the plausible WRONG FIX it catches:
// `a_conforming_builtin_class_is_still_admitted_and_runs` and
// `the_disposable_implicit_grant_still_admits_a_builtin_class`. Every OTHER
// base-green shape moved to the conformance corpus (the harvest list is
// `/var/tmp/bezel-scratch/rev-m55/corpus-candidates/` — `s5_1_1080` …
// `s5_1_1094` — and the handback names the case for each shape).
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §5.1 refusal at a conversion whose target is a declaration-less
// built-in interface. The wording is §5.1's own ("not implicitly convertible
// to the target type (§5.1)") — the SAME text the ordinary (user-interface)
// path produces for the same class, so the two paths cannot drift.
void expectRefusedAtTheConversion(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // The RUNTIME shape: the program must NOT run. On the base it ran — and
    // it died with exit 139 (core dumped) on the first member call through
    // the interface.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "not implicitly convertible"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
}

// A binding whose declared type is `target`, initialized from the source
// expression `src` — and then a MEMBER CALL through the interface, so the
// base's NULL dispatch is reached (the base SEGFAULTS on it; the fix refuses
// the conversion, so the program never runs).
std::string bindingProgram(const char* target, const char* src,
                            const char* memberCall) {
    return std::string("module Conf;\n"
                       "public class Program\n"
                       "  public static method Main(): int\n"
                       "    var x: ") +
           target + " := " + src + ";\n" + memberCall +
           "\n"
           "    Console.WriteLine(\"done\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The §29.2 for-in over the interface — the member call the base faults on.
constexpr const char* kEnumerateCall = "    for var v in x do Console.WriteLine(v); end;";
// The §2.14 agent surface — the member call the base faults on.
constexpr const char* kWriteStringCall = "    x.WriteString(\"ab\");";

// The FFI-BOUNDARY BUFFER program (stdlib §10.1–§10.3): the buffer is bound
// to its OWN type first, because each of the three classes has NO public
// constructor ("No public constructor; obtained via factory methods") — so the
// standard library's own factory is the legal source — and the INTERFACE
// binding is the §5.1 question.
std::string ffiBufferProgram(const char* typeName, const char* factory) {
    return std::string("module Conf;\n"
                       "public class Program\n"
                       "  public static method Main(): int\n"
                       "    var b: ") +
           typeName + " := " + factory + ";\n" +
           "    var x: IEnumerable<int> := b;\n"
           "    for var v in x do Console.WriteLine(v); end;\n"
           "    Console.WriteLine(\"done\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// THE ISSUE'S REPRO. §5.1 + §14.2 rule 1: `Object` lists no interface
// (§8.1), so it conforms to nothing but `IDisposable` — and the §5.1 row "a
// type to an interface it implements or conforms to" has no subject. The
// binding is a compile error at the initializer.
//
// Before the fix the compiler ADMITTED the program (rc=0, no diagnostic) and
// the binary SEGFAULTED (exit 139, core dumped).
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           an_object_source_is_refused_at_a_builtin_interface_binding) {
    const JitResult r = runAot(bindingProgram("IEnumerable<int>", "new Object()",
                                               kEnumerateCall));
    expectRefusedAtTheConversion(r);
}

// The SOURCE NEEDS NOT BE `Object`. The issue's own measurement: "IT IS NOT
// 'THE OBJECT-SOURCE HOLE' — THE SOURCE NEEDS NOT BE `Object`. `new
// StringBuilder()` segfaults identically. ⇒ ANY DECLARATION-LESS BUILT-IN
// CLASS SOURCE."
//
// `StringBuilder` (stdlib §3.1: "public class StringBuilder" — no inheritance
// clause) and `Random` (stdlib §2.7: "public class Random") list NO built-in
// interface, so they conform to nothing at all.
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_stringbuilder_source_is_refused_at_a_builtin_interface_binding) {
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IEnumerable<int>", "new StringBuilder()",
                       kEnumerateCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IEnumerable<int>", "new Random()", kEnumerateCall)));
}

// The four §2.14 / §2.15 HEADS with a built-in CLASS source. These are the
// heads #10722 closed for a USER-CLASS source; the built-in CLASS source
// never reached that fix's arm (the shared predicate DEFERRED), so
// `new Object()` at `ISerializer` survived it — and the program SEGFAULTED
// (issue #10723).
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           the_four_serialization_heads_refuse_a_builtin_class_source) {
    expectRefusedAtTheConversion(runAot(
        bindingProgram("ISerializer", "new Object()", kWriteStringCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IDeserializer", "new Object()", kWriteStringCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("ISerializable", "new Object()", kWriteStringCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IDeserializable", "new Object()", kWriteStringCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("ISerializer", "new StringBuilder()", kWriteStringCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("ISerializable", "new Random()", kWriteStringCall)));
}

// THE INSTANTIATION MISMATCH. stdlib §4.20 declares
// `public class Counter<K>: IEnumerable<DictionaryEntry<K, int>>`, so
// `Counter<int>` conforms to `IEnumerable<DictionaryEntry<int, int>>` (§14.1
// substitutes the receiver's own arguments) and to NO other instantiation of
// that head — so `IEnumerable<int>` is not one of them.
//
// The base ADMITTED the pair (the variance search found no candidate and
// conservatively accepted) and the program SEGFAULTED (exit 139).
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_counter_source_is_refused_at_a_mismatched_instantiation) {
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IEnumerable<int>", "new Counter<int>()",
                       kEnumerateCall)));
}

// THE HEAD MISMATCH. stdlib §6.5 declares
// `public class EventSource<T>: IEvent<T>` — the producer-side face, and the
// ONLY interface it lists — so `EventSource<int>` conforms to `IEvent<int>`
// and to no `IEnumerable<int>`.
//
// The base ADMITTED the pair and the program SEGFAULTED (exit 139).
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           an_event_source_source_is_refused_at_an_unrelated_head) {
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IEnumerable<int>", "new EventSource<int>()",
                       kEnumerateCall)));
}

// The HOUSE-WIDE declaration-less built-in interface family — the issue's
// measurement is that the crash is not specific to the §2.14 heads. These
// four are the heads whose interface slot the base built as a NULL dispatch.
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           the_collection_family_heads_refuse_a_builtin_class_source) {
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IEnumerator<int>", "new Object()", kEnumerateCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IAsyncEnumerable<int>", "new Object()",
                       kEnumerateCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IReadOnlyCollection<int>", "new Object()",
                       kEnumerateCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IReadOnlyList<int>", "new Object()", kEnumerateCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("ICollection<int>", "new Object()", kEnumerateCall)));
    expectRefusedAtTheConversion(runAot(
        bindingProgram("IList<int>", "new Object()", kEnumerateCall)));
}

// A BOXED VALUE at a built-in interface target. `var o: Object := 5;` boxes
// the value (§8.6), and the boxed value's static type is `Object` — which
// conforms to nothing but `IDisposable` (§8.1 / §14.2 rule 1), so the
// conversion is a §5.1 error.
//
// The base ADMITTED the program (the `Object`-source arm returned early for a
// declaration-less built-in interface target, so no conformance question was
// ever asked) and the program SEGFAULTED (exit 139).
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_boxed_value_is_refused_at_a_builtin_interface_binding) {
    const JitResult r = runAot(
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var o: Object := 5;\n"
        "    var x: IEnumerable<int> := o;\n"
        "    for var v in x do Console.WriteLine(v); end;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheConversion(r);
}

// THE ADMITTING TWIN — the suite's boundary control. A built-in class that
// DOES conform to the interface must still be ADMITTED and RUN correctly:
// stdlib §4.4 declares `public class Array<T>: IList<T>, …`, so `Array<int>`
// conforms to `IEnumerable<int>` (§4.1 / §4.12) — and to `IList<int>`,
// `IReadOnlyList<int>`, `ICollection<int>` and `IReadOnlyCollection<int>`.
//
// This row is RED under a plausible WRONG fix — one that refuses every
// non-conforming pair without reading the standard library's declaration
// (which would refuse `Array<int>` here) — and it is the suite's leak
// control: the loop runs the program 200× so a leak would show.
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_conforming_builtin_class_is_still_admitted_and_runs) {
    const std::string program =
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var a: Array<int> := new Array<int>();\n"
        "    var e: IEnumerable<int> := a;\n"
        "    var l: IList<int> := a;\n"
        "    var rl: IReadOnlyList<int> := a;\n"
        "    var c: ICollection<int> := a;\n"
        "    var rc: IReadOnlyCollection<int> := a;\n"
        "    for var v in e do Console.WriteLine(v); end;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    for (int i = 0; i < 200; ++i) {
        const JitResult r = runAot(program);
        BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("done") != std::string::npos);
    }
}

// THE §28.2 IMPLICIT GRANT IS NOT LOST. §28.2: "every class conforms to
// `IDisposable` without listing it", and stdlib §2.10: "Every class implicitly
// implements `IDisposable`". `Array<T>` is a CLASS (stdlib §4.4: "public class
// Array<T>: IList<T>, …"), so `var d: IDisposable := new Array<int>();` is a
// legal §5.1 conversion and must stay ADMITTED.
//
// This row is GREEN on the base and MUST stay green: it is the over-refusal
// guard for the disposal family — a fix that answers "does not conform" for a
// built-in class at every head (the class's own declaration lists no
// `IDisposable`) would refuse this legal program.
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           the_disposable_implicit_grant_still_admits_a_builtin_class) {
    const JitResult r = runAot(
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d: IDisposable := new Array<int>();\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("done") != std::string::npos);
}

// --- THE FFI-BOUNDARY BUFFER CLASSES (fix-forward of the review's F2) ---
//
// stdlib §10.1 declares `public class CString` — NO inheritance clause, so
// §14.2 rule 1 has nothing to read and the class lists NO interface.
// stdlib §10.2 declares `public class WString` — NO inheritance clause
// either.
// stdlib §10.3 declares `public class RawBytes` — NO inheritance clause
// either.
// So each conforms to NOTHING but `IDisposable` — §28.2's implicit grant
// ("every class conforms to `IDisposable` without listing it"), which stdlib
// §2.10 states as one.
//
// MEASURED on the base (r30-c1) — and on the FIRST fix's tip, whose modelled
// set omitted these three names: the conversion was ADMITTED with NO
// diagnostic, and the program then SEGFAULTED (exit 139, core dumped) on the
// first member call through the interface. The issue's own harm, at the
// issue's own shape: a compiler-known built-in class with no conformance.
//
// The buffer is bound to its OWN type first, because stdlib §10.1–§10.3 give
// each class NO public constructor ("No public constructor; obtained via
// factory methods") — so the stdlib's own factory is the legal source.
BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_cstring_source_is_refused_at_a_builtin_interface_binding) {
    expectRefusedAtTheConversion(runAot(
        ffiBufferProgram("CString", "CString.From(\"abc\")")));
}

BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_wstring_source_is_refused_at_a_builtin_interface_binding) {
    expectRefusedAtTheConversion(runAot(
        ffiBufferProgram("WString", "WString.From(\"abc\")")));
}

BEZEL_TEST(decl_less_builtin_iface_builtin_class_source_10723,
           a_rawbytes_source_is_refused_at_a_builtin_interface_binding) {
    expectRefusedAtTheConversion(runAot(
        ffiBufferProgram("RawBytes", "RawBytes.From(new Array<byte>())")));
}
