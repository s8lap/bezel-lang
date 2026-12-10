// Regression for #9162 — the `?.` spelling of a BARE member reference over a
// CONCRETE built-in collection head was silently DROPPED, while the `.`
// spelling PERFORMS the read (or REFUSES the reference).
//
// THE ISSUE (silent wrong code, §7.5, §26.5 rule 2, §27.6, v0.361). The `?.`
// spelling of a bare reference to a member a concrete builtin collection head
// DOES declare — `d?.Keys`, `xs?.Capacity`, `q?.Add` — was silently DROPPED:
// the access was left untyped, codegen lowered the enclosing statement to
// nothing behind the #2434 / #3079 warnings, and the program exited 0 with
// empty stdout.
//
// THE RULE.
//
//   §7.5 (v0.359): "`x?.M` returns null if `x` is null; otherwise it performs
//   the access. The result type is always nullable" — the `?.` spelling
//   PERFORMS the same access the `.` spelling does, and its result is
//   nullable.
//   §26.5 rule 2 (v0.359): "The outcome is the same for every member access
//   on a value, not only a call — a property or field read or write, and a
//   method reference, which resolves its member exactly as the call does —
//   with a `?.` or postfix-`!` receiver read at its underlying non-nullable
//   type (§7.5, §7.8)" — the two spellings of ONE member may not disagree
//   about whether the member EXISTS, nor about what the access does.
//   §27.6 (v0.340): a bare reference to an instance method is a legitimate
//   Bezel formation — but over these heads the compiler cannot yet FORM a
//   function value (no per-family `MethodSymbol` synthesis), so the honest
//   answer is the `.` spelling's own §27.6 refusal.
//
// MEASURED on the base (r30-c1 @ 67fd94162), 16 concrete heads x each head's
// own declared surface (217 shapes), the `.` spelling and the `?.` spelling
// disagreed in exactly three shapes — `Array.Sorted`, `Array.Reversed` and
// `Array.Slice`, all of them BARE METHOD references the `?.` spelling
// ACCEPTED (the access was left untyped, codegen degraded the local to a
// zero-initialized slot behind #2434's warning, exit 0, empty stdout) where
// the `.` spelling REFUSED. The PROPERTY reads (`Dictionary.Keys`,
// `Dictionary.Values`, `Array.Capacity`, `Array.IsReadOnly`, …) were the
// other half: the `.` spelling PERFORMED the read and the `?.` spelling
// dropped it.
//
// THE FIX.
//
//   * A BARE METHOD reference over a concrete built-in head is now REFUSED by
//     the `?.` spelling with the `.` spelling's OWN §27.6 sentence: the `?.`
//     resolver asks the `.` resolver (over a receiver placeholder carrying
//     the receiver's non-nullable type — the #10022 arm's shape) and KEEPS
//     ITS REFUSAL. One resolver, one sentence, one decision.
//   * A PROPERTY read over a concrete built-in head is now PERFORMED by the
//     `?.` spelling, with §7.5's null short-circuit and its nullable
//     result: `Keys` / `Values` over a `Dictionary<K, V>` /
//     `OwningDictionary<K, V>`, `Capacity` over an `Array<T>` /
//     `OwningArray<T>`, and `IsReadOnly` over the concrete heads that
//     declare it.
//
// THE ROWS. Every row below is RED on the base and GREEN on the tip.
//
// A NOTE ON THE `Keys` / `Values` SNAPSHOT. stdlib §4.8's `Keys` is a
// look-don't-take VIEW, and the compiler represents it with a fresh snapshot
// array. The `.` spelling's snapshot is released only when it is the
// RECEIVER OF A CALL (the #9490 terminal-call registration); a snapshot held
// in a local is never released — a pre-existing gap that belongs to the
// ownership/disposal campaign (#9543), NOT to this issue. The `?.` spelling
// mints the same snapshot, so it leaks the same way the `.` spelling does.
// The rows below therefore observe the READ (the value, the null
// short-circuit, the refusal) and do not assert a leak oracle: `runAot`
// runs its programs with `ASAN_OPTIONS=detect_leaks=0` anyway, so a leak
// oracle would be vacuous here.
//
// The rows are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's own program, verbatim (§ "Repro" of the issue), with the `?.`
// spelling of the member the head DECLARES.
const char* kIssueProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    var q: Dictionary<int, int>? := d;\n"
    "    Console.WriteLine(q?.Keys);\n"
    "  end Main;\n"
    "end Program;\n";

// The `.` spelling of the SAME member — the reference the `?.` spelling must
// agree with (§26.5 rule 2).
const char* kDotProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    var q: Dictionary<int, int>? := d;\n"
    "    Console.WriteLine(q.Keys);\n"
    "  end Main;\n"
    "end Program;\n";

// The message the `.` spelling's §27.6 refusal reads. The `?.` spelling must
// quote it byte for byte.
const char* kBareRefSentence =
    "a bare reference to `Add` (language spec §27.6) is not yet supported on "
    "`Dictionary` (stdlib §4.8, #2537)";

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The FIRST error the compiler reported, with the `<path>:<line>:<col>: `
// prefix the driver adds stripped — the two spellings' messages are compared
// on that text, so the comparison is about the SENTENCE and not about where
// each spelling happened to point.
std::string firstErrorText(const JitResult& r) {
    const std::string all = diagnosticText(r);
    const std::size_t nl = all.find('\n');
    std::string first = (nl == std::string::npos) ? all : all.substr(0, nl);
    // Strip the location prefix: "<path>:<line>:<col>: <message>".
    const std::size_t c1 = first.find(':');
    if (c1 != std::string::npos) {
        const std::size_t c2 = first.find(':', c1 + 1);
        if (c2 != std::string::npos) {
            const std::size_t c3 = first.find(':', c2 + 1);
            if (c3 != std::string::npos) first = first.substr(c3 + 1);
        }
    }
    const std::size_t sp = first.find_first_not_of(" \t");
    return (sp == std::string::npos) ? first : first.substr(sp);
}

}  // namespace

// ===========================================================================
// THE FAIL-WITHOUT BLOCK — every row RED on the base, GREEN on the tip.
// ===========================================================================

// THE ISSUE'S OWN PROGRAM, VERBATIM.
//
// §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
// access. The result type is always nullable" — so `q?.Keys` has the type
// `IReadOnlyCollection<int>?`, and handing that to `Console.WriteLine`, whose
// parameter is non-nullable, is §7's error ("the argument to
// `Console.WriteLine` is nullable but the target type is non-nullable (§7)").
//
// That refusal IS the read: it is what a TYPED access produces. The base
// produced no refusal at all — the access was left untyped, codegen dropped
// the whole statement behind #3079's warning ("the argument of this
// `Console.WriteLine` failed to lower to a value, so the whole statement
// emits nothing — not even the line terminator"), and the program exited 0
// with empty stdout.
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_keys_property_read_is_typed_spec_7_5) {
    auto r = runAot(kIssueProgram);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the argument to `Console.WriteLine` is nullable but the target "
           "type is non-nullable (§7)"));
}

// THE SAME MEMBER, READ. The `?.` spelling PERFORMS the read the `.` spelling
// performs (§7.5), so the snapshot holds the dictionary's ONE key.
//
// Base: the access was left untyped, so the local `k` had no type and the
// program did not compile at all.
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_keys_property_read_is_performed_spec_7_5) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var d := new Dictionary<int, int>();\n"
        "    d[1] := 7;\n"
        "    var q: Dictionary<int, int>? := d;\n"
        "    var k := q?.Keys;\n"
        "    Console.WriteLine((k?.Count ?? -1).ToString());\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}

// THE NULL SHORT-CIRCUIT (§7.5: "`x?.M` returns null if `x` is null;
// otherwise it performs the access"). With a null receiver the access does
// NOT occur and the result is null.
//
// Base: the access was left untyped, so the local `k` had no type and the
// program did not compile at all.
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_keys_property_read_short_circuits_on_a_null_receiver_spec_7_5) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var q: Dictionary<int, int>? := null;\n"
        "    var k := q?.Keys;\n"
        "    if k is null then\n"
        "      Console.WriteLine(\"null\");\n"
        "    else\n"
        "      Console.WriteLine(\"notnull\");\n"
        "    end if;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("null\n"));
}

// THE SIBLING PROPERTY. stdlib §4.8 declares
// `public readonly property Values: IReadOnlyCollection<V>;` — the same
// shape as `Keys`, and the same `?.` spelling.
//
// Base: the access was left untyped and the statement was dropped behind
// #3079's warning (exit 0, empty stdout).
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_values_property_read_is_typed_spec_7_5) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var d := new Dictionary<int, int>();\n"
        "    var q: Dictionary<int, int>? := d;\n"
        "    Console.WriteLine(q?.Values);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the argument to `Console.WriteLine` is nullable but the target "
           "type is non-nullable (§7)"));
}

// THE CONCRETE-HEAD PROPERTY. stdlib §4.4 declares
// `public property Capacity: int;` on `Array<T>` (and §4.5 on
// `OwningArray<T>`), and the `.` spelling reads it. The `?.` spelling must
// read the SAME value (§7.5: "otherwise it performs the access"), with its
// result lifted to nullable.
//
// The row compares the two spellings' values rather than pinning a number:
// the array's capacity is the runtime's growth capacity, not a spec constant.
//
// Base: `xs?.Capacity` was left untyped, so the local had no type and the
// program did not compile at all.
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_capacity_property_read_is_performed_spec_7_5) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var a := new Array<int>();\n"
        "    a.Add(1);\n"
        "    var q: Array<int>? := a;\n"
        "    var cq := q?.Capacity;\n"
        "    var cd := a.Capacity;\n"
        "    if (cq ?? -1) = cd then\n"
        "      Console.WriteLine(\"same\");\n"
        "    else\n"
        "      Console.WriteLine(\"diff\");\n"
        "    end if;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("same\n"));
}

// THE OTHER CONCRETE-HEAD PROPERTY. stdlib §4.1: "`IsReadOnly` is `false` for
// every standard collection implementing `ICollection<T>`" — the `.`
// spelling lowers the read to that constant, and the `?.` spelling must read
// the SAME value.
//
// The row uses a NULL receiver, because that is where the two answers DIVERGE
// observably: §7.5 — "`x?.M` returns null if `x` is null; otherwise it
// performs the access" — so the `?.` spelling of a null receiver answers
// NULL, while the base's DROPPED access degraded the local to a
// zero-initialized slot (a `false`), which is not null.
//
// Base: the local degraded to `false` behind #2434's warning, so the row
// printed "False"; with the fix the access short-circuits and the row prints
// "True".
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_isreadonly_property_read_is_performed_spec_7_5) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var q: Array<int>? := null;\n"
        "    var rq := q?.IsReadOnly;\n"
        "    Console.WriteLine((rq ?? true).ToString());\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// THE BARE METHOD REFERENCE. §27.6: a bare reference to an instance method
// is a legitimate Bezel formation, but over these heads no function value
// can be formed yet — so the `.` spelling REFUSES it ("a bare reference to
// `Add` (language spec §27.6) is not yet supported on `Dictionary` (stdlib
// §4.8, #2537): …"). §26.5 rule 2 (v0.359) forbids the `?.` spelling from
// disagreeing, so the `?.` spelling must quote the SAME sentence.
//
// The row compiles BOTH spellings and compares their sentences byte for
// byte — the two spellings of ONE member may not drift apart.
//
// Base: the `?.` spelling ACCEPTED the reference, the access was left
// untyped, codegen degraded the local to a zero-initialized slot behind
// #2434's warning (exit 0, empty stdout) — a SILENT DROP where the `.`
// spelling refuses.
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_bare_method_reference_is_refused_like_the_dot_spelling_spec_27_6) {
    auto q = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var d := new Dictionary<int, int>();\n"
        "    var q: Dictionary<int, int>? := d;\n"
        "    var f := q?.Add;\n"
        "    Console.WriteLine(\"done\");\n"
        "  end Main;\n"
        "end Program;\n");
    auto dot = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var d := new Dictionary<int, int>();\n"
        "    var q: Dictionary<int, int>? := d;\n"
        "    var f := q.Add;\n"
        "    Console.WriteLine(\"done\");\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(q.ran);
    BEZEL_EXPECT_TRUE(q.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(q, kBareRefSentence));
    BEZEL_EXPECT_FALSE(dot.ran);
    BEZEL_EXPECT_TRUE(dot.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(dot, kBareRefSentence));
    // The two spellings quote the SAME sentence (§26.5 rule 2).
    BEZEL_EXPECT_EQ(firstErrorText(q), firstErrorText(dot));
}

// THE SAME, for the member the base's `#3376` arm typed: `Array.Sorted`.
//
// Base: `xs?.Sorted` was ACCEPTED (the `#3376` materializer arm typed it as
// a CALL's result) and codegen had no lowering for it — the access degraded
// to a zero-initialized slot behind #2434's warning (exit 0, empty stdout) —
// while the `.` spelling REFUSED it with §27.6's sentence.
BEZEL_TEST(sema_nullcond_builtin_collection_bare_member_9162,
           the_qmark_bare_materializer_reference_is_refused_like_the_dot_spelling_spec_27_6) {
    auto q = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var a := new Array<int>();\n"
        "    var q: Array<int>? := a;\n"
        "    var f := q?.Sorted;\n"
        "    Console.WriteLine(\"done\");\n"
        "  end Main;\n"
        "end Program;\n");
    auto dot = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var a := new Array<int>();\n"
        "    var q: Array<int>? := a;\n"
        "    var f := q.Sorted;\n"
        "    Console.WriteLine(\"done\");\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(q.ran);
    BEZEL_EXPECT_TRUE(q.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        q, "a bare reference to `Sorted` (language spec §27.6) is not yet "
           "supported on `Array<T>`"));
    BEZEL_EXPECT_FALSE(dot.ran);
    BEZEL_EXPECT_TRUE(dot.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        dot, "a bare reference to `Sorted` (language spec §27.6) is not yet "
             "supported on `Array<T>`"));
    BEZEL_EXPECT_EQ(firstErrorText(q), firstErrorText(dot));
}
