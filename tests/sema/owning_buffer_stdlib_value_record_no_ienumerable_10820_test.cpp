// Spec-derived regression test for issue #10820.
//
// §5.1 ("Reference conversions"), §14.2 (*Interface conformance* rule 1),
// §12.9 (variance), stdlib §4.14 (`OwningBuffer<T>`, `Span<T>`,
// `ReadOnlySpan<T>`), stdlib §5 (the LINQ operators), stdlib §2.5 / §2.6 /
// §4.8 / §9.8 (the stdlib value records), v0.363.
//
// THE RULE. stdlib §4.14 declares `OwningBuffer<T>` TWICE — once per
// category of T:
//
//   public class OwningBuffer<T>: IEnumerable<T?>            // class T only
//   public class OwningBuffer<T>                              // no IEnumerable conformance
//
// and says so in prose: "The two presentations are different specializations
// of the same generic class. The compiler resolves T's category at
// instantiation and emits the appropriate slot semantics." So the
// `IEnumerable<T?>` conformance — and with it the whole stdlib §5 LINQ
// surface — belongs to the CLASS-typed presentation ALONE.
//
// T's category is decided by §4.14's own value-typed list: "primitives,
// records, enums, value-like and borrow-bearing choices, non-move-only inline
// arrays". The STDLIB's own value types are RECORDS — stdlib §2.5 declares
// `public record DateTime: IComparable<DateTime>, IEquatable<DateTime>`,
// §2.6 declares `public record Guid: IComparable<Guid>, IEquatable<Guid>`,
// §4.8 declares `public record DictionaryEntry<K, V>(Key: K, Value: V)`,
// §9.8 declares `public record Range<T>: IEnumerable<T>` — so a `Guid` /
// `DateTime` / `Range<int>` / `DictionaryEntry<K, V>` element is a value-typed
// T and the value-typed presentation applies.
//
// THE DEFECT (issue #10820, MEASURED on the base r30-c1). #10790's category
// test read a USER record / enum / choice and a non-string primitive, so the
// STDLIB value records fell outside it: they stayed CLASS-typed for §4.14's
// purposes, the buffer kept its `IEnumerable<T?>` conformance, and the
// conversion was ADMITTED. The admitted conversion is not merely unsound — it
// is MEMORY-UNSAFE: the interface view strides NULLABLE slots over the
// buffer's PLAIN value slots, so the walk reads past the end of the
// allocation.
//
//   `OwningBuffer<Guid>`    at `IEnumerable<Guid?>`    → ADMITTED; under
//       AddressSanitizer: "heap-buffer-overflow ... READ of size 24" in
//       `bz$arrenum$f24$Current`.
//   `OwningBuffer<DateTime>` at `IEnumerable<DateTime?>` → ADMITTED;
//       "heap-buffer-overflow ... READ of size 16" in `bz$arrenum$f16$Current`.
//
// The same root left the §5 LINQ OPERATORS admitted on a value-typed buffer
// (only `Count()` was closed, by #6128): `b.Select(…)` compiled and RAN, and
// `b.ToArray()` compiled and printed `0` for a two-slot buffer — a WRONG
// answer, not a refusal.
//
// THE FIX. The §4.14 presentation split is read from the element's own
// category, and a STDLIB VALUE RECORD counts as a value-typed T. The
// declaration's record-ness is read from the compiler's own models of the
// standard library's declarations (`isStdlibValueBuiltinType` and
// `isPositionalCtorOnlyBuiltinRecord`) — never from a name list written for
// this fix. The §5 LINQ operators are refused on a value-typed buffer the
// same way `Count()` is (#6128), and the same way for the `?.` spelling.
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The §5.1 refusal at a conversion whose target is a declaration-less
// built-in interface. The wording is §5.1's own ("not implicitly convertible
// to the target type (§5.1)") — the SAME text the ordinary (user-interface)
// path reports for the same class, so the two paths cannot drift.
void expectRefusedAtTheConversion(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // The RUNTIME shape: the program must NOT run. On the base it ran — and
    // it died with an AddressSanitizer heap-buffer-overflow in the
    // enumerator.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "not implicitly convertible"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
}

// The §5-LINQ-operator refusal on a VALUE-typed `OwningBuffer<T>` — the
// same shape as #6128's `Count()` refusal, extended to the whole §5 surface.
void expectRefusedAtTheLinqOperator(const JitResult& r,
                                     const char* member) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("no member `") + member + "` on `OwningBuffer<T>`")
               .c_str()));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "stdlib §4.14"));
}

// The issue's literal repro: a STDLIB VALUE RECORD element (`Guid`, stdlib
// §2.6) bound to the interface the value-typed presentation does NOT
// declare.
//
// `IEnumerable<Guid?>` is the head the compiler's own §26.5 table published
// for `OwningBuffer<T>` at EVERY T (the NULLABLE form of the buffer's own
// type parameter, §7.1), so the base's answer for `OwningBuffer<Guid>` was
// "conforms".
std::string guidBindingProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var e: IEnumerable<Guid?> := new OwningBuffer<Guid>(2);\n"
        "    var n := 0;\n"
        "    for var x in e do n := n + 1; end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The ARGUMENT face of the same conversion, with the OTHER §2.5 stdlib value
// record (`DateTime`).
std::string dateTimeArgumentProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Walk(xs: IEnumerable<DateTime?>): int\n"
        "    var n := 0;\n"
        "    for var x in xs do n := n + 1; end;\n"
        "    return n;\n"
        "  end Walk;\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<DateTime>(2);\n"
        "    Console.WriteLine(Walk(b));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A GENERIC stdlib value record — stdlib §9.8's
// `public record Range<T>: IEnumerable<T>`. The row reads a stdlib record the
// compiler models as a GENERIC builtin, so it pins the rule and not just the
// `Guid` spelling.
std::string rangeBindingProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var e: IEnumerable<Range<int>?> := new OwningBuffer<Range<int>>(2);\n"
        "    var n := 0;\n"
        "    for var x in e do n := n + 1; end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A stdlib value record the compiler models as a POSITIONAL builtin record —
// stdlib §4.8's `public record DictionaryEntry<K, V>(Key: K, Value: V)`. It
// is the §4.8 record the `Dictionary<K, V>` entry type is built from, so the
// row reads the shape §4.8 names.
std::string dictionaryEntryBindingProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var e: IEnumerable<DictionaryEntry<string, int>?> := new OwningBuffer<DictionaryEntry<string, int>>(2);\n"
        "    var n := 0;\n"
        "    for var x in e do n := n + 1; end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The #6128 `Count()` refusal, now reaching a STDLIB VALUE RECORD too. On
// the base `isDefinitelyValueTypedElem` read a USER record only, so
// `OwningBuffer<Guid>.Count()` was ADMITTED and answered a count read
// through the mismatched interface view.
std::string countOnStdlibValueRecordProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<Guid>(2);\n"
        "    Console.WriteLine(b.Count().ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A §5 LINQ OPERATOR on a value-typed buffer. `Select` is the issue's own
// example: on the base it compiled and RAN.
std::string selectOnValueTypedBufferProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<int>(2);\n"
        "    var r := b.Select(lambda(x: int) => x + 1);\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A §5 MATERIALIZER on a value-typed buffer. `ToArray` on the base
// compiled and printed `0` for a two-slot buffer — a WRONG answer (#2434's
// silent zero-degrade), which is worse than a refusal.
std::string toArrayOnValueTypedBufferProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<int>(2);\n"
        "    using var a := b.ToArray();\n"
        "    Console.WriteLine(a.Length.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The `?.` SPELLING of the same operator — §7.5 rule 2 ("`x?.M` resolves `M`
// as `x.M` does"), so the file must hold one answer for the two
// punctuations.
std::string nullConditionalSelectProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<int>(2);\n"
        "    var r := b?.Select(lambda(x: int) => x + 1);\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The `?.` SPELLING with a SAME-NAMED USER EXTENSION — §26.5 rule 2 read
// with §7.5. The extension IS the member for `b?.Select(…)`, exactly as it
// is for `b.Select(…)`; the two spellings of ONE member cannot disagree.
//
// MEASURED: on the base (r30-c1) this program compiled and printed `42`.
// The first attempt at this fix (the rejected commit `6d4002375`) REFUSED
// it, because its `?.` arm did not carry the `.`-form's user-extension
// escape — a §26.5 rule 2 violation and a regression of a legal program.
std::string nullConditionalSelectWithUserExtensionProgram() {
    return
        "module Conf;\n"
        "extension OwningBuffer<int>\n"
        "  public method Select(f: (int) -> int): int => 42;\n"
        "end;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<int>(2);\n"
        "    var r := b?.Select(lambda(x: int) => x + 1);\n"
        "    Console.WriteLine(r!.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The CROSS-MODULE receiver shape of the same refusal — REAL modules. The
// receiver's TypeRef is reconstructed from the exporting module's ARTIFACT,
// so it carries no `astNode`: the `.`-form's shape test reads that shape
// too (its `importedName` clause), and the `?.` form must refuse the same
// program.
//
// The exporting module returns an `OwningBuffer<int>` — a VALUE-typed
// element, so the value-typed presentation applies (stdlib §4.14) and no
// stdlib §5 operator reaches the buffer.
std::vector<ModuleSource> crossModuleNullConditionalSelectModules() {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public class Lib\n"
                    "  public static method MakeInt(): OwningBuffer<int>\n"
                    "    return new OwningBuffer<int>(2);\n"
                    "  end MakeInt;\n"
                    "end Lib;\n"});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib as l;\n"
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var b := l.Lib.MakeInt();\n"
                    "    var r := b?.Select(lambda(x: int) => x + 1);\n"
                    "    Console.WriteLine(\"ok\");\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n"});
    return mods;
}

// The §12.9 VARIANCE LATTICE behind stdlib §5's `Concat` — the second
// consumer of the §4.14 presentation split.
//
// MEASURED on the base (r30-c1): `Array<Object>.Concat(Array<Guid>)`
// compiled and RAN. With the value-typed presentation split widened to the
// STDLIB value records, the §12.9 lattice refuses it: "Variance applies
// only when the type argument is a reference type" (spec §12.9), and `Guid`
// is a `public record` (stdlib §2.6) — a VALUE type — so an `Array<Guid>`
// element is not an `Array<Object>` one. The §5.1 lattice already refused
// the same conversion; this row pins that the two lattices now AGREE.
std::string concatObjectWithGuidElementProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var a := new Array<Object>(2);\n"
        "    using var b := new Array<Guid>(2);\n"
        "    var r := a.Concat(b);\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// THE ISSUE'S REPRO (the initializer face). stdlib §4.14's VALUE-typed
// presentation of `OwningBuffer<T>` lists NO interface, so
// `OwningBuffer<Guid>` conforms to nothing at `IEnumerable<Guid?>` and
// §5.1's row has no subject: the binding is a compile error at the
// initializer.
//
// Before the fix the compiler ADMITTED the program (rc=0, no diagnostic) and
// the binary died with an AddressSanitizer heap-buffer-overflow in the
// enumerator.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_stdlib_value_record_buffer_is_refused_at_an_ienumerable_binding) {
    expectRefusedAtTheConversion(runAot(guidBindingProgram()));
}

// THE ARGUMENT FACE of the same conversion, with the OTHER §2.5 stdlib value
// record. The base admitted it too, and the argument's own enumerator walked
// the value-typed buffer's plain slots as nullable ones.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_stdlib_value_record_buffer_is_refused_at_an_ienumerable_argument) {
    expectRefusedAtTheConversion(runAot(dateTimeArgumentProgram()));
}

// A GENERIC stdlib value record (stdlib §9.8's `Range<T>`). The row reads a
// stdlib record the compiler models as a GENERIC builtin, so it pins the
// rule and not just the `Guid` spelling.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_generic_stdlib_value_record_buffer_is_refused_at_an_ienumerable_binding) {
    expectRefusedAtTheConversion(runAot(rangeBindingProgram()));
}

// A stdlib value record the compiler models as a POSITIONAL builtin record
// (stdlib §4.8's `DictionaryEntry<K, V>`) — the third shape of stdlib value
// record, beside the §2.5/§2.6/§9.8 ones and the generic one.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_positional_stdlib_value_record_buffer_is_refused_at_an_ienumerable_binding) {
    expectRefusedAtTheConversion(runAot(dictionaryEntryBindingProgram()));
}

// THE #6128 REFUSAL, REACHED. `Count()` is the §5 operator #6128 closed on a
// value-typed buffer; on the base the category test read a USER record only,
// so a STDLIB value record slipped past it and `b.Count()` was ADMITTED.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_stdlib_value_record_buffer_is_refused_at_the_count_operator) {
    const JitResult r = runAot(countOnStdlibValueRecordProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "no member `Count` on `OwningBuffer<T>`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "stdlib §4.14"));
}

// A §5 LINQ OPERATOR on a value-typed buffer — the issue's own second
// example. On the base `b.Select(…)` compiled and RAN.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_value_typed_buffer_is_refused_at_a_linq_operator) {
    expectRefusedAtTheLinqOperator(runAot(selectOnValueTypedBufferProgram()),
                                   "Select");
}

// A §5 MATERIALIZER on a value-typed buffer. On the base `b.ToArray()`
// compiled and printed `0` for a two-slot buffer — a wrong answer, which is
// worse than a refusal.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_value_typed_buffer_is_refused_at_a_linq_materializer) {
    expectRefusedAtTheLinqOperator(runAot(toArrayOnValueTypedBufferProgram()),
                                   "ToArray");
}

// The `?.` SPELLING of the same operator — §7.5 rule 2 ("`x?.M` resolves `M`
// as `x.M` does"), so the two punctuations must give one answer. On the base
// `b?.Select(…)` compiled with no diagnostic.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_value_typed_buffer_is_refused_at_a_null_conditional_linq_operator) {
    expectRefusedAtTheLinqOperator(runAot(nullConditionalSelectProgram()),
                                   "Select");
}

// THE `?.` SPELLING WITH A SAME-NAMED USER EXTENSION (§26.5 rule 2 read
// with §7.5). The extension IS the member, so the call stays ACCEPTED and
// RUNS — the `.`-form's answer for the same program.
//
// This row is the fix-forward's REGRESSION GUARD, not a fail-without row:
// the base (r30-c1) admits and runs it too (MEASURED: it printed `42`), so
// the row is GREEN on the base by design. It is RED under the plausible
// wrong fix this commit's first attempt was (the rejected commit
// `6d4002375`, whose `?.` arm refused a same-named user extension the
// `.`-form admits), and the commit body names that wrong fix.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_null_conditional_linq_operator_with_a_user_extension_stays_admitted) {
    const JitResult r =
        runAot(nullConditionalSelectWithUserExtensionProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n");
}

// THE CROSS-MODULE `?.` TWIN — REAL modules (the exporting module's
// ARTIFACT carries the receiver's TypeRef, so the receiver has no
// `astNode`). The `.`-form refuses this program; the `?.` form must refuse
// it too (§7.5 rule 2), or the very refusal this fix introduces stays open
// across a module boundary.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_null_conditional_linq_operator_on_a_cross_module_buffer_is_refused) {
    expectRefusedAtTheLinqOperator(
        runAotModules(crossModuleNullConditionalSelectModules(), "App"),
        "Select");
}

// THE §12.9 VARIANCE LATTICE behind stdlib §5's `Concat` — the flip this
// fix causes and names. A VALUE-typed element (stdlib §2.6's `Guid`, a
// `public record`) admits identity only, so
// `Array<Object>.Concat(Array<Guid>)` is REFUSED — the same answer the
// §5.1 lattice already gave for the same conversion.
//
// MEASURED on the base (r30-c1): this program compiled and RAN.
BEZEL_TEST(owning_buffer_stdlib_value_record_no_ienumerable_10820,
           a_value_record_element_is_refused_at_the_linq_variance_lattice) {
    const JitResult r = runAot(concatObjectWithGuidElementProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "§12.9"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "a value-typed element admits identity only"));
}
