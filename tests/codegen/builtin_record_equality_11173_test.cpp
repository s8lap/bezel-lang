// Spec-derived regression test for issue #11173 — `=` / `<>` on two equal
// `ExceptionInfo` or `DictionaryEntry<K, V>` values answered `False`.
//
// THE SPEC.
//
// Language spec §9.1 ("Positional records"), verbatim:
//
//     "For each positional record, the compiler generates:
//      - A primary constructor whose parameters are the positional fields, in
//        declaration order.
//      - Public read-only properties, one per positional field, with the same
//        names …
//      - Value equality (`=`, `<>`) based on all positional fields (those
//        marked `equality skip` excepted — §9.2) — generated only when every
//        participating positional field is of an admissible component type
//        (§9.3) …
//      - `Equals(T)` over the participating positional fields, agreeing with
//        the generated `=` …
//      - `GetHashCode` based on the same participating positional fields."
//
// Language spec §8.3 ("`Equals` and `GetHashCode`"), the table's row:
//
//     | Positional record | Field-by-field value equality (admissible
//       component fields only, §9.3; otherwise no default and comparison is a
//       compile error) | Hash of all positional fields |
//
// and §8.3's law: "`GetHashCode` must satisfy: if `a.Equals(b)` then
// `a.GetHashCode() = b.GetHashCode()`".
//
// The two records this issue names are POSITIONAL RECORDS:
//
//   * spec §31.4: `public record ExceptionInfo(TypeName: string, Message:
//     string, StackTrace: string);`
//   * stdlib §4.8: `public record DictionaryEntry<K, V>(Key: K, Value: V);`
//
// ⇒ both compare over their declared positional fields, each field at its own
// declared type (a `string` field by §4.6's CONTENT, a nested record by
// §9.1's transitivity, a `T?` by §8.4's null-safe `=`).
//
// THE DEFECT (issue #11173, MEASURED on staging 5f4b906a5).
//
//     var a := new ExceptionInfo("T", "M", "S");
//     var b := new ExceptionInfo("T", "M", "S");
//     Console.WriteLine(a = b);       // printed `False`
//
// and the same for `DictionaryEntry<string, int>`. The cause: the compiler
// models these built-in records WITHOUT a user `ast::TypeDecl`, so every
// record path that keys on a `TypeSymbol` (the equality synthesis, the
// per-field dispatch, the hash fold) never saw them — the comparison fell to
// the LLVM-SHAPE fallback, which compares each component at its SHAPE: a
// `string` component by POINTER. Two records with equal CONTENT therefore
// compared UNEQUAL, and the whole family followed: a `Set<ExceptionInfo>`
// never found an equal element, a `Dictionary<ExceptionInfo, V>` never found
// an equal key, an `Array<ExceptionInfo>.IndexOf` answered -1.
//
// THE FIX. The built-in records' DECLARED COMPONENTS become the SAME member
// list the user-record path reads (`sema::builtinRecordComponents`), and the
// ONE per-member comparison (`Emitter::emitRecordEqualityOverMembers`) and
// the ONE hash fold read it — so a built-in record compares exactly as the
// equivalent user record does, and §8.3's hash-equality law holds.
//
// ROUND 2 (the same issue, a second defect the first fix introduced). The
// member list became the ONE source of a record's comparison, but the
// comparison read an EMPTY list as "no information" and fell back to the
// LLVM-SHAPE comparison, which compares every layout slot — the SKIPPED ones
// included. So a record whose EVERY field is `equality skip` compared its
// skipped fields and answered `False` (base `True`), silently, and a `Set`
// of such records held two entries.
//
// §9.2 (v0.376), the `equality skip` clause, "All members skipped": "A
// record whose every storage component is equality-skipped has an empty
// participating set and takes the zero-auto-property equality and hashing
// semantics above …: every pair of values equal, a fixed implementation-
// defined hash". So an EMPTY member list means "always equal", and the
// comparison must read the list's PRESENCE, not its emptiness.
//
// Cite: §9.1, §9.2, §8.3, §8.4, §31.4, stdlib §4.8, v0.376.

#include <initializer_list>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// A program whose body is `body`; the driver prints each line.
std::string program(const std::string& body,
                    const std::string& decls = std::string()) {
    return
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        + decls +
        "public class Program\n"
        "  public static method Main(): int\n"
        + body +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The row's oracle: the program must COMPILE, RUN to completion, print
// EXACTLY `expected` (one line per printed line) and exit 0.
//
// `runAot` fills `diagnostics` only on a REJECT, so a row that asserts on
// the output is not vacuous on a program that compiles: the expected text is
// read off the program's own stdout, and it is compared EXACTLY — a stray
// extra line (a duplicated value, a count that did not change) fails the
// row, where a substring test would not.
void expectOutput(const std::string& body,
                  std::initializer_list<const char*> expected,
                  const std::string& decls = std::string()) {
    JitResult r = runAot(program(body, decls));
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string want;
    for (const char* e : expected) {
        if (!want.empty()) want += "\n";
        want += e;
    }
    BEZEL_EXPECT_EQ(r.stdoutText, want + "\n");
}

}  // namespace

// ── §9.1 / §8.3: the built-in record compares over its POSITIONAL FIELDS ──
//
// Two `ExceptionInfo` values with equal content are EQUAL. (Red on the base:
// the comparison compared the three `string` components by POINTER.)
BEZEL_TEST(builtin_record_equality_11173,
           exception_info_equality_is_field_by_field) {
    expectOutput(
        "    var a := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var b := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    Console.WriteLine(a = b);\n",
        {"True"});
}

// `<>` is the negation of `=` (§8.4), so two equal `ExceptionInfo` values are
// NOT unequal. (Red on the base: `True`.)
BEZEL_TEST(builtin_record_equality_11173,
           exception_info_inequality_is_the_negation) {
    expectOutput(
        "    var a := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var b := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    Console.WriteLine(a <> b);\n",
        {"False"});
}

// The comparison is by CONTENT (§4.6), not by identity: the two records
// carry DISTINCT string objects with equal content. (Red on the base.)
BEZEL_TEST(builtin_record_equality_11173,
           exception_info_equality_compares_string_content) {
    expectOutput(
        "    var t := \"Ty\" + \"pe\";\n"
        "    var a := new ExceptionInfo(t, \"M\", \"S\");\n"
        "    var b := new ExceptionInfo(\"Type\", \"M\", \"S\");\n"
        "    Console.WriteLine(a = b);\n",
        {"True"});
}

// A difference in ANY positional field makes the records unequal (§9.1's
// "based on all positional fields"), and the equal pair stays equal — so the
// row pins the FIELD-BY-FIELD reading on both sides. (Red on the base: the
// equal pair compared by POINTER and answered `False`.)
BEZEL_TEST(builtin_record_equality_11173,
           exception_info_equality_reads_every_positional_field) {
    expectOutput(
        "    var a := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var b := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var c := new ExceptionInfo(\"T\", \"M2\", \"S\");\n"
        "    var d := new ExceptionInfo(\"T\", \"M\", \"S2\");\n"
        "    Console.WriteLine(a = b);\n"
        "    Console.WriteLine(a = c);\n"
        "    Console.WriteLine(a = d);\n",
        {"True", "False", "False"});
}

// stdlib §4.8's `DictionaryEntry<K, V>` is a positional record too, so its
// two components compare field-by-field — the `Key` by §4.6's CONTENT.
// (Red on the base.)
BEZEL_TEST(builtin_record_equality_11173,
           dictionary_entry_equality_is_field_by_field) {
    expectOutput(
        "    var a := new DictionaryEntry<string, int>(\"k\", 1);\n"
        "    var b := new DictionaryEntry<string, int>(\"k\", 1);\n"
        "    Console.WriteLine(a = b);\n"
        "    Console.WriteLine(a <> b);\n",
        {"True", "False"});
}

// §9.1's transitivity: a record whose field is a built-in record compares
// that field by the built-in record's own field-by-field equality — exactly
// as it does for a nested USER record. (Red on the base: the field's
// components compared by POINTER.)
BEZEL_TEST(builtin_record_equality_11173,
           user_record_over_a_builtin_record_field) {
    expectOutput(
        "    var a := new Holder(new ExceptionInfo(\"T\", \"M\", \"S\"));\n"
        "    var b := new Holder(new ExceptionInfo(\"T\", \"M\", \"S\"));\n"
        "    Console.WriteLine(a = b);\n",
        {"True"},
        "public record Holder(E: ExceptionInfo);\n");
}

// §8.4: equality over a NULLABLE operand is null-safe — two present values
// compare by their content, one absent and one present are unequal, two
// absent are equal. (Red on the base for the two-present case.)
BEZEL_TEST(builtin_record_equality_11173,
           nullable_exception_info_equality_is_null_safe) {
    expectOutput(
        "    var a: ExceptionInfo? := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var b: ExceptionInfo? := new ExceptionInfo(\"T\", \"M\", \"S\");\n"
        "    var c: ExceptionInfo? := null;\n"
        "    Console.WriteLine(a = b);\n"
        "    Console.WriteLine(a = c);\n"
        "    Console.WriteLine(c = c);\n",
        {"True", "False", "True"});
}

// stdlib §4.10's `Set<T>` dedupes by the element's own §8.3 hash/equality
// pair, so a set of `ExceptionInfo` holds ONE entry for two equal values and
// FINDS an equal (distinct-object) element. (Red on the base: two entries,
// and `Contains` answered `False`.)
BEZEL_TEST(builtin_record_equality_11173,
           set_of_exception_info_dedupes_and_finds_equal_values) {
    expectOutput(
        "    var s := new Set<ExceptionInfo>();\n"
        "    s.Add(new ExceptionInfo(\"T\", \"M\", \"S\"));\n"
        "    s.Add(new ExceptionInfo(\"T\", \"M\", \"S\"));\n"
        "    Console.WriteLine(s.Count);\n"
        "    Console.WriteLine(s.Contains(new ExceptionInfo(\"T\", \"M\", \"S\")));\n",
        {"1", "True"});
}

// stdlib §4.8's `Dictionary<K, V>` looks a key up by the same §8.3 pair, so
// an equal key is FOUND. (Red on the base: `ContainsKey` answered `False`.)
BEZEL_TEST(builtin_record_equality_11173,
           dictionary_keyed_by_exception_info_finds_an_equal_key) {
    expectOutput(
        "    var d := new Dictionary<ExceptionInfo, int>();\n"
        "    d.Add(new ExceptionInfo(\"T\", \"M\", \"S\"), 7);\n"
        "    Console.WriteLine(d.ContainsKey(new ExceptionInfo(\"T\", \"M\", \"S\")));\n"
        "    Console.WriteLine(d[new ExceptionInfo(\"T\", \"M\", \"S\")]);\n",
        {"True", "7"});
}

// stdlib §4.4's `Array<T>` equality search (`Contains` / `IndexOf`) is the
// same §8.3 pair, so an equal element is FOUND and its index reported.
// (Red on the base: `Contains` answered `False` and `IndexOf` answered -1.)
BEZEL_TEST(builtin_record_equality_11173,
           array_of_exception_info_finds_an_equal_element) {
    expectOutput(
        "    var a := new Array<ExceptionInfo>();\n"
        "    a.Add(new ExceptionInfo(\"T\", \"M\", \"S\"));\n"
        "    Console.WriteLine(a.Contains(new ExceptionInfo(\"T\", \"M\", \"S\")));\n"
        "    Console.WriteLine(a.IndexOf(new ExceptionInfo(\"T\", \"M\", \"S\")));\n",
        {"True", "0"});
}

// ── §9.2's `equality skip` clause: the ALL-skipped record is ALWAYS equal ──
//
// §9.2 (v0.376), the `equality skip` clause, "All members skipped",
// verbatim:
//
//   "A record whose every storage component is equality-skipped has an empty
//    participating set and takes the zero-auto-property equality and hashing
//    semantics above (`with` and `ToString` are unaffected — the storage is
//    present): every pair of values equal, a fixed implementation-defined
//    hash, `ToString` rendering the auto-properties, skipped or not. Defined,
//    no diagnostic — the zero-property record draws none, and an all-skipped
//    record is the same value semantically."
//
// and §9.2's zero-auto-property paragraph:
//
//   "A body-only record with zero auto-properties (and no other storage) is
//    auto-hashable by the membership rule above. The generated `=` returns
//    `true` for every pair of values; the generated `GetHashCode` returns a
//    fixed implementation-defined constant …"
//
// ⇒ a record whose EVERY field is `equality skip` has an EMPTY participating
// set, so its `=` is TRUE for every pair — and the hash half folds none of
// its members either, so §8.3's "if `a.Equals(b)` then
// `a.GetHashCode() = b.GetHashCode()`" holds.
//
// (A control: green on the base, red if the comparison reads an EMPTY member
// list as "unknown" and falls to the LLVM-SHAPE fallback, which compares the
// SKIPPED members, so `new S1(1) = new S1(2)` answers `False`, silently.)
BEZEL_TEST(builtin_record_equality_11173,
           equality_skip_on_every_field_makes_every_pair_equal) {
    expectOutput(
        "    var a := new S1(1);\n"
        "    var b := new S1(2);\n"
        "    Console.WriteLine(a = b);\n"
        "    Console.WriteLine(a <> b);\n"
        "    Console.WriteLine(a.Equals(b));\n",
        {"True", "False", "True"},
        "public record S1(X: int equality skip);\n");
}

// stdlib §4.8's `Dictionary<K, V>` looks a key up by the same §8.3 pair, so
// an all-skipped record is FOUND as a key — and the value it was stored with
// comes back. (A control: green on the base, red under the same wrong fix.)
BEZEL_TEST(builtin_record_equality_11173,
           equality_skip_on_every_field_finds_an_equal_dictionary_key) {
    expectOutput(
        "    var d := new Dictionary<S1, int>();\n"
        "    d.Add(new S1(1), 7);\n"
        "    Console.WriteLine(d.ContainsKey(new S1(2)));\n"
        "    Console.WriteLine(d[new S1(3)]);\n",
        {"True", "7"},
        "public record S1(X: int equality skip);\n");
}
