// fix #10940 / spec §4.2 *Target-typed integer constants*, §5.1 *Constant
// narrowing*, §15.4 *Collection literals*, §16.1 *The element type of a range
// literal* (v0.376).
//
// THE DEFECT. §4.2, verbatim: "An unsuffixed integer literal (decimal,
// hexadecimal, or binary spelling alike) whose value exceeds `int`'s range
// has no standalone type: it is an integer compile-time constant (§17.14)
// admitted exactly where §5.1's constant narrowing admits one — at a declared
// integer target whose range contains it, taking that target's type,
// including every written-declared-type position (§17.7) whose written type
// is an integer type (`var x: long := 3_000_000_000;`) and the two
// component-typed sites beside the family that §5.1 names, a
// collection-literal element and an enum constant value (§10.2)".
//
// §5.1 says the same of the constant narrowing: "it covers every
// written-declared-type position (§17.7) and the two component-typed sites
// beside that family (a collection-literal element, an enum constant value)".
// And §16.1 adds the range literal's endpoint: "The literal is read as a
// `Range<T>` when every written endpoint converts to `T` under §5.1 — a
// constant by its value, any other endpoint by the conversion table — and
// each endpoint is then a `T`".
//
// So a collection literal's ELEMENT and a range literal's ENDPOINT each have
// a declared target type, and the §4.2 widening must reach it. It did not:
// the widening was reached only where the POSITION's own type was a wider
// integer type (the typed local #184, the typed field #1576, the typed
// property, the assignment, the return, the call argument, the enum
// constant), so
//
//     var a: Array<long> := [3_000_000_000];
//
// was refused with "integer literal does not fit in `int`; add a suffix
// (`L` for long, `U`/`UL` for unsigned) to widen it (§5)" — even though the
// very same value is admitted one line away as
//
//     var x: long := 3_000_000_000;      // admitted, prints 3000000000
//
// THE FIX. The §4.2 widening reaches the element / endpoint through the SAME
// mechanism a typed declaration uses (`currentLiteralWideningHint_`, #184) —
// ONE widening rule, not a second one — carried to the literal's own visit
// by the written target type the position supplies.
//
// Every row below is RED on the base (the program is REFUSED there with the
// §4.2 "does not fit in `int`" error) and GREEN with the fix: the program
// compiles, runs, and PRINTS THE VALUE — so the row also pins that codegen
// stored the widened value at its declared width and did not cut it to 32
// bits (§5.1: "never a silent truncation").
//
// The shapes that must STAY REFUSED — a value beyond the element type's own
// range (`Array<byte>` with 3_000_000_000, `Array<long>` with 2^63, a
// `double` target, an untyped context) — are conformance-corpus cases, not
// gtest rows: a row that is green on the base pins nothing. They live under
// the lane's probe directory (`corpus-candidates/`) and are named in the
// handback.
//
// The ORACLE is `runAot` (the strict AOT path, the only oracle a new row
// uses). Every accepted program is RUN and its stdout is asserted.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The shared prelude: every program prints through `Console.WriteLine`, so
// the value the row asserts is the value the program PRODUCED.
std::string program(const std::string& body) {
    return "module M; import System; public class Program "
           "public static method Main(): int " +
           body +
           " return 0; end Main; end Program;";
}

// The program's stdout with the trailing whitespace removed — `WriteLine`
// ends the line, and the assertion is about the VALUE, not the terminator.
std::string trimmed(const std::string& s) {
    std::size_t end = s.size();
    while (end > 0 && (s[end - 1] == '\n' || s[end - 1] == '\r' ||
                       s[end - 1] == ' ' || s[end - 1] == '\t'))
        --end;
    return s.substr(0, end);
}

// The shared assertion for an ACCEPTED program: it compiles, it RUNS, it
// exits 0, and its stdout IS `expected` — the value the widened literal
// must have, at the element's declared width.
//
// The stdout assertion is the half that matters for the value: a program
// that compiled but stored the literal at 32 bits would print a truncated
// number, and this row would be RED. The comparison is EXACT (not a
// substring): a program that printed the right digits among others would
// not pass here.
void expectRunsPrinting(const std::string& src, const std::string& expected) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), expected);
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ============================================================================
// The collection-literal ELEMENT — §4.2's component-typed site, §5.1's
// "collection-literal elements (§15.4)".
// ============================================================================

// The issue's own repro: `var a: Array<long> := [3_000_000_000];`.
//
// RED on the base: "integer literal does not fit in `int`; add a suffix
// (`L` for long, `U`/`UL` for unsigned) to widen it (§5)".
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<long> := [3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// The same shape at an `ulong` element type — the target's range contains the
// value, so §4.2 admits it and takes the target's type.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_ulong_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<ulong> := [3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// The same shape at a `uint` element type.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_uint_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<uint> := [3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// The NEGATIVE value: `-3_000_000_000` is the immediate operand of a unary
// minus over an over-`int` literal, and §4.2's widening reaches it through
// the same target (§5.1: "a constant whose value does not fit the target's
// range is a compile error at the conversion site — never a silent
// truncation" — the value here FITS the `long` target).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_negative_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<long> := [-3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "-3000000000");
}

// The EXACT limit of the element's type: `long.MaxValue` fits the `long`
// target, so §4.2 admits it — and the printed value is the whole 64-bit
// number, which is also the codegen half of the row (a 32-bit cut would
// print a different number).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_at_limit_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<long> := [9223372036854775807]; "
                "Console.WriteLine(a[0]); "),
        "9223372036854775807");
}

// `ulong.MaxValue` — beyond `long`'s range, so only the `ulong` target holds
// it.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_ulong_element_at_limit_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<ulong> := [18446744073709551615]; "
                "Console.WriteLine(a[0]); "),
        "18446744073709551615");
}

// `uint.MaxValue`.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_uint_element_at_limit_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<uint> := [4294967295]; "
                "Console.WriteLine(a[0]); "),
        "4294967295");
}

// The other §15.4 sequence-shaped heads: the widening reaches the element
// type of EACH of them, not only `Array`'s.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           set_long_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Set<long> := [3_000_000_000]; "
                "Console.WriteLine(a.Count); "),
        "1");
}

BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           stack_long_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Stack<long> := [3_000_000_000]; "
                "Console.WriteLine(a.Count); "),
        "1");
}

BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           queue_long_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Queue<long> := [3_000_000_000]; "
                "Console.WriteLine(a.Count); "),
        "1");
}

BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           linkedlist_long_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: LinkedList<long> := [3_000_000_000]; "
                "Console.WriteLine(a.Count); "),
        "1");
}

// The INLINE-ARRAY target (`[N]T`): §15.4's list names it, and its element
// type is the slot type.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           inline_array_long_element_widens_spec_15_4) {
    expectRunsPrinting(
        program("var a: [1]long := [3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// The DICTIONARY's VALUE position — §5.1's "collection-literal elements"
// covers the value slot too (the dictionary's `V`).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           dictionary_long_value_widens_spec_5_1) {
    expectRunsPrinting(
        program("var d: Dictionary<string, long> := [\"a\": 3_000_000_000]; "
                "Console.WriteLine(d[\"a\"]); "),
        "3000000000");
}

// The DICTIONARY's KEY position — the other slot of the same literal.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           dictionary_long_key_widens_spec_5_1) {
    expectRunsPrinting(
        program("var d: Dictionary<long, string> := [3_000_000_000: \"a\"]; "
                "Console.WriteLine(d.Count); "),
        "1");
}

// The NESTED literal: the outer element's type is `Array<long>`, and the
// inner literal's element is widened against IT — the target travels down
// one level.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           nested_array_long_element_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<Array<long>> := [[3_000_000_000]]; "
                "Console.WriteLine(a[0][0]); "),
        "3000000000");
}

// A NULLABLE element type (`long?`): §5.1's nullable lifting admits the
// constant at the nullable form of the target.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_nullable_long_element_widens_spec_5_1) {
    expectRunsPrinting(
        program("var a: Array<long?> := [3_000_000_000]; "
                "Console.WriteLine(a[0] ?? 0); "),
        "3000000000");
}

// The HEXADECIMAL and BINARY spellings — §4.2: "An unsuffixed integer
// literal (decimal, hexadecimal, or binary spelling alike)".
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_hex_spelling_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<long> := [0xB2D05E00]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_binary_spelling_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<long> := "
                "[0b1011_0010_1101_0000_0101_1110_0000_0000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// ============================================================================
// The POSITIONS the target type is written at — §17.7's written-declared-
// type positions.
// ============================================================================

// The CALL-ARGUMENT position (§17.7 (vi): "an argument at a determined
// parameter type").
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_argument_widens_spec_4_2) {
    const std::string src =
        "module M; import System; public class Program "
        "public static method Take(xs: Array<long>): long "
        "return xs[0]; end Take; "
        "public static method Main(): int "
        "Console.WriteLine(Take([3_000_000_000])); "
        "return 0; end Main; end Program;";
    expectRunsPrinting(src, "3000000000");
}

// The FIELD-INITIALIZER position (§17.7 (i)).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_field_initializer_widens_spec_4_2) {
    const std::string src =
        "module M; import System; public class Holder "
        "public Xs: Array<long> := [3_000_000_000]; "
        "public constructor() end constructor; end Holder; "
        "public class Program "
        "public static method Main(): int "
        "using var h: Holder := new Holder(); "
        "Console.WriteLine(h.Xs[0]); "
        "return 0; end Main; end Program;";
    expectRunsPrinting(src, "3000000000");
}

// The RETURN position (§17.7 (v)).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_return_widens_spec_4_2) {
    const std::string src =
        "module M; import System; public class Program "
        "public static method Make(): owned Array<long> "
        "return [3_000_000_000]; end Make; "
        "public static method Main(): int "
        "Console.WriteLine(Make()[0]); "
        "return 0; end Main; end Program;";
    expectRunsPrinting(src, "3000000000");
}

// The DEFAULT-PARAMETER-VALUE position (§17.7 (iii)).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_default_value_widens_spec_4_2) {
    const std::string src =
        "module M; import System; public class Program "
        "public static method Take(xs: Array<long> := [3_000_000_000]): long "
        "return xs[0]; end Take; "
        "public static method Main(): int "
        "Console.WriteLine(Take()); "
        "return 0; end Main; end Program;";
    expectRunsPrinting(src, "3000000000");
}

// The ASSIGNMENT position (§17.7 (iv)).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_assignment_widens_spec_4_2) {
    expectRunsPrinting(
        program("var a: Array<long> := [1]; "
                "a := [3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// The typed LOCAL CONST position (§17.7 (ii): "a `var`/`const` declaration
// with a written type").
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_local_const_widens_spec_4_2) {
    expectRunsPrinting(
        program("const a: Array<long> := [3_000_000_000]; "
                "Console.WriteLine(a[0]); "),
        "3000000000");
}

// ============================================================================
// The range literal's ENDPOINT — §16.1.
// ============================================================================

// `var r: Range<long> := 0..3_000_000_000;` — §16.1: "a declared `Range<T>`
// location (`var r: Range<long> := 0..10;`, …) … The literal is read as a
// `Range<T>` when every written endpoint converts to `T` under §5.1 — a
// constant by its value … and each endpoint is then a `T`".
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           range_long_endpoint_widens_spec_16_1) {
    expectRunsPrinting(
        program("var r: Range<long> := 0..3_000_000_000; "
                "Console.WriteLine(r.End ?? 0); "),
        "3000000000");
}

// The endpoint at the EXACT limit of the range's `T`.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           range_long_endpoint_at_limit_widens_spec_16_1) {
    expectRunsPrinting(
        program("var r: Range<long> := 0..9223372036854775807; "
                "Console.WriteLine(r.End ?? 0); "),
        "9223372036854775807");
}

// A range literal as a COLLECTION-LITERAL ELEMENT: the element's type is
// `Range<long>`, so the endpoint is widened against it — the target travels
// through the collection literal into the nested range literal.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           range_in_array_element_widens_spec_16_1) {
    expectRunsPrinting(
        program("var a: Array<Range<long>> := [0..3_000_000_000]; "
                "Console.WriteLine(a[0].End ?? 0); "),
        "3000000000");
}

// The range literal at a CALL-ARGUMENT position (§16.1's "an argument at a
// `Range<T>` parameter").
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           range_long_endpoint_argument_widens_spec_16_1) {
    const std::string src =
        "module M; import System; public class Program "
        "public static method Take(r: Range<long>): long "
        "return r.End ?? 0; end Take; "
        "public static method Main(): int "
        "Console.WriteLine(Take(0..3_000_000_000)); "
        "return 0; end Main; end Program;";
    expectRunsPrinting(src, "3000000000");
}

// A range literal over a `uint` / `ulong` element type.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           range_uint_endpoint_widens_spec_16_1) {
    expectRunsPrinting(
        program("var r: Range<uint> := 0..3_000_000_000; "
                "Console.WriteLine(r.End ?? 0); "),
        "3000000000");
}

BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           range_ulong_endpoint_widens_spec_16_1) {
    expectRunsPrinting(
        program("var r: Range<ulong> := 0..3_000_000_000; "
                "Console.WriteLine(r.End ?? 0); "),
        "3000000000");
}

// ============================================================================
// The CHECKED-ORACLE rows — the ASan / LSan net, over a loop of 200 and
// over a program that also carries strings (the two shapes the lane brief
// names for the forced-ASan leg).
// ============================================================================

// The literal is rebuilt on every iteration and the widened value is read
// back, under the checked oracle: the ASan net sees the heap array's
// element slot, and the LSan net sees that the array is released each time.
//
// RED on the base for the same reason as the rows above (the base refuses
// the literal outright).
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_loop_200_checked_spec_4_2) {
    const std::string src =
        "module M; import System; public class Program "
        "public static method Main(): int "
        "var total: long := 0; "
        "var i := 0; "
        "while i < 200 do "
        "  var a: Array<long> := [3_000_000_000]; "
        "  total := total + a[0]; "
        "  i := i + 1; "
        "end; "
        "Console.WriteLine(total); "
        "return 0; end Main; end Program;";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 × 3_000_000_000 — a sum that only reads right at 64 bits.
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), "600000000000");
    assertNoLeak(r);
}

// The same widening in a program that ALSO carries strings — the shape the
// forced-ASan leg names, so the sanitizer net sees both the widened integer
// slot and a managed string's own allocation.
BEZEL_TEST(collection_literal_integer_literal_widening_10940,
           array_long_element_with_strings_checked_spec_4_2) {
    const std::string src =
        "module M; import System; public class Program "
        "public static method Main(): int "
        "var names: Array<string> := [\"alpha\", \"beta\"]; "
        "var values: Array<long> := [3_000_000_000]; "
        "Console.WriteLine(names[1]); "
        "Console.WriteLine(values[0]); "
        "return 0; end Main; end Program;";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // Two lines: the managed string's own value and the widened integer.
    BEZEL_EXPECT_TRUE(r.stdoutText.find("beta") != std::string::npos);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("3000000000") != std::string::npos);
    // Nothing else was printed — no sanitizer report, no stray value.
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), "beta\n3000000000");
    assertNoLeak(r);
}
