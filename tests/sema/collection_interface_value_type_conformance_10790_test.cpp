// Spec-derived regression test for issue #10790 — the SPAN / COLLECTION family
// of the same defect.
//
// §5.1 ("Reference conversions"), §14.2 (*Interface conformance* rules 1-2),
// §15.1 (*Inline arrays*), §8.7 (`Dispose` is not on `Object`), stdlib §3.3 /
// §4.14 / §4.15 / §4.16 (`ReadOnlyStringSpan`, `Span<T>`, `ReadOnlySpan<T>`,
// `ArraySpan<T>`, `ReadOnlyArraySpan<T>`), v0.377.
//
// THE RULE. §5.1's implicit reference conversions are a CLOSED list, and the
// row that reaches an interface is "a type to an interface it implements or
// conforms to: classes by declaration or inheritance (§11.2); records and
// enums by declaration (§9.6, §10.5); primitives by the compiler-provided
// conformances (§11.8)". §14.2's rules 1-2 decide that conformance.
//
// The five SPAN VIEWS are RECORDS the standard library declares:
//
//   public record ReadOnlyStringSpan(Source: string, Start: int, Length: int)
//   public record Span<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)
//   public record ReadOnlySpan<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)
//   public record ArraySpan<T>(Source: Array<T>, Start: int, Length: int)
//   public record ReadOnlyArraySpan<T>(Source: Array<T>, Start: int, Length: int)
//
// and stdlib §4.16 says of them, verbatim: "They implement no common
// interface". So a span view conforms to NO built-in interface, and an
// INLINE ARRAY is a VALUE TYPE (§15.1) that lists no interface and cannot —
// §8.7 names the population outright: "Static classes, records, enums,
// choices, primitives, and inline arrays do not implement `IDisposable`".
//
// THE DEFECT. The conversion site (§5.1's own check) asked the house's ONE
// §14.2 conformance engine — `candidateConformsToDeclLessBuiltinIface`,
// sema/TypeBoundConformance.hpp — only for the `Object` root and for a
// declaration-less built-in CLASS, so the two source populations the
// DECLARATION-KEYED `Named`↔`Named` block cannot see were ADMITTED at a
// declaration-less built-in interface target.
//
// MEASURED on the base (r30-c1, d74ba724b), with NO diagnostic at any
// severity:
//
//   * `var e: IEnumerable<int> := a.AsSpan();` over an `ArraySpan<int>`;
//   * `var e: IEnumerable<int> := ia;` over a `[3]int`;
//   * the same two values at an `IEnumerable<int>` PARAMETER.
//
// and each of those programs then reached the BACKEND with a malformed
// module — "Load operand must be a pointer." at the local's first member call,
// "Call parameter type does not match function signature!" at the parameter —
// because a value that is not a collection was handed to a collection
// interface.
//
// THE FIX. The SAME engine, asked about the SAME question ("does this source
// conform to this interface?"), with its source population widened to the
// populations it DECIDES: the standard library's value RECORDS (the span views
// among them — §14.2 rule 2 reads the standard library's own declaration) and
// the inline arrays (a new arm: an inline array is neither a class nor a
// record, so §14.2 rules 1-2 decide it).
//
// THE ROWS. Every row below is RED on the base: the base ADMITS the program
// (no diagnostic at all), so the refusal assertions fail. The ADMITTING
// TWINS — the shapes that must keep compiling (`Array<T>` at
// `IEnumerable<T>`, `Range<T>` at `IEnumerable<T>`, `string` at
// `IEnumerable<char>`, a span view at a `for` loop, an inline array at a `for`
// loop) — are carried in the producer's probe directory under
// `corpus-candidates/`, where a spec-decided verdict belongs; no gtest row
// here is GREEN on the base.
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §5.1 refusal for a source that conforms to nothing at the target
// interface — the wording the ORDINARY (user-interface) path reports for the
// same class, so the two paths cannot drift.
void expectNotConvertible(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "not implicitly convertible to the target type (§5.1)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§14.2"));
}

const char* kPreamble =
    "module Conf;\n"
    "import System;\n"
    "import System.Collections.Generic;\n";

// The four span views over an `Array<T>` and over an `OwningBuffer<T>`, each
// at an `IEnumerable<int>` LOCAL (stdlib §4.12) — the span views themselves
// are stdlib §4.14 / §4.15's records.
std::string spanViewLocalProgram(const char* decl, const char* value) {
    return std::string(kPreamble) +
           "public class Program\n"
           "  public static method Main(): int\n" +
           value +
           "    var e: IEnumerable<int> := s;\n"
           "    Console.WriteLine(0);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The same value at an `IEnumerable<int>` PARAMETER — the position that
// reached the backend with "Call parameter type does not match function
// signature!" on the base.
std::string spanViewParameterProgram(const char* value) {
    return std::string(kPreamble) +
           "public class Program\n"
           "  private static method Takes(x: IEnumerable<int>): int => 0;\n"
           "  public static method Main(): int\n" +
           value +
           "    Console.WriteLine(Takes(s));\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* kArraySpanValue =
    "    var a: Array<int> := [1, 2, 3];\n"
    "    var s: ArraySpan<int> := a.AsSpan();\n";
const char* kReadOnlyArraySpanValue =
    "    var a: Array<int> := [1, 2, 3];\n"
    "    var s: ReadOnlyArraySpan<int> := a.AsReadOnlySpan();\n";
const char* kSpanValue =
    "    var b := new OwningBuffer<int>(3);\n"
    "    var s: Span<int> := b.AsSpan();\n";
const char* kReadOnlySpanValue =
    "    var b := new OwningBuffer<int>(3);\n"
    "    var s: ReadOnlySpan<int> := b.AsReadOnlySpan();\n";

}  // namespace

// stdlib §4.15's `ArraySpan<T>` — a record that implements no interface
// (stdlib §4.16) — at an `IEnumerable<int>` local (stdlib §4.12).
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           an_array_span_view_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(spanViewLocalProgram("", kArraySpanValue)));
}

// stdlib §4.15's `ReadOnlyArraySpan<T>` — the read-only twin.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           a_read_only_array_span_view_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(spanViewLocalProgram("", kReadOnlyArraySpanValue)));
}

// stdlib §4.14's `Span<T>` — the buffer-backed twin.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           a_buffer_span_view_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(spanViewLocalProgram("", kSpanValue)));
}

// stdlib §4.14's `ReadOnlySpan<T>` — the read-only buffer-backed twin.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           a_read_only_buffer_span_view_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(spanViewLocalProgram("", kReadOnlySpanValue)));
}

// stdlib §3.3's `ReadOnlyStringSpan` — the fifth span view, over a `string`.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           a_string_span_view_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(
        "module Conf;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ReadOnlyStringSpan := new ReadOnlyStringSpan(\"abc\", 0, 3);\n"
        "    var e: IEnumerable<char> := s;\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}

// THE PARAMETER POSITION — §9.7's own list of the positions a value may not
// reach ("a parameter, plain or `scoped`, a local, …"). On the base this
// program reached the backend with malformed IR.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           an_array_span_view_at_a_collection_interface_parameter_is_refused) {
    expectNotConvertible(runAot(spanViewParameterProgram(kArraySpanValue)));
}

// THE INLINE ARRAY — a value type that lists no interface and cannot
// (§15.1, §14.2 rules 1-2).
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           an_inline_array_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(
        "module Conf;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var ia: [3]int := [1, 2, 3];\n"
        "    var e: IEnumerable<int> := ia;\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}

// THE INLINE ARRAY AT A PARAMETER — the position that reached the backend
// with "Call parameter type does not match function signature!" on the base.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           an_inline_array_at_a_collection_interface_parameter_is_refused) {
    expectNotConvertible(runAot(
        "module Conf;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  private static method Takes(x: IEnumerable<int>): int => 0;\n"
        "  public static method Main(): int\n"
        "    var ia: [3]int := [1, 2, 3];\n"
        "    Console.WriteLine(Takes(ia));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}

// THE LIST INTERFACE — stdlib §4.1's `IList<T>`, the other collection head
// the collection family reaches.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           an_array_span_view_at_a_list_interface_is_refused) {
    expectNotConvertible(runAot(
        "module Conf;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var a: Array<int> := [1, 2, 3];\n"
        "    var s: ArraySpan<int> := a.AsSpan();\n"
        "    var e: IList<int> := s;\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}

// THE INLINE ARRAY AT A LIST INTERFACE.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           an_inline_array_at_a_list_interface_is_refused) {
    expectNotConvertible(runAot(
        "module Conf;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var ia: [3]int := [1, 2, 3];\n"
        "    var e: IList<int> := ia;\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}

// THE OTHER STANDARD-LIBRARY VALUE TYPES — the same population the span views
// belong to (stdlib §2.5 / §2.6 / §6.1 / §10.0's value records), read by the
// same §14.2 rule 2.
BEZEL_TEST(collection_interface_value_type_conformance_10790,
           a_standard_library_value_type_at_a_collection_interface_is_refused) {
    expectNotConvertible(runAot(
        "module Conf;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d: DateTime := DateTime.MinValue;\n"
        "    var e: IEnumerable<int> := d;\n"
        "    Console.WriteLine(0);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}
