// Spec-derived regression test for issue #10098 — a NULLABLE type argument
// meets the #2974 "produced no value" gate: `new DrainedEntry<int?, R>(1, new
// R(1))` and `new DictionaryEntry<int?, int>(1, 2)` are REFUSED although §5.1's
// nullable conversions admit them (campaign builtin-call-admission, lane
// r45-m53-drained-widen).
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.361) ----------------------
//
// stdlib §4.9 (v0.361) declares the §4.9 entry CLASS verbatim:
//
//     public class DrainedEntry<K, V>: IDisposable where V: class
//       public constructor(key: K, owned value: V);  // ownership of value transfers in
//       public readonly property Key: K;             // borrow / value copy of the key
//       public owned Value: V;                        // owned — DrainedEntry is a class,
//                                                     //   so it may own its Value field
//     end DrainedEntry;
//
// stdlib §4.8 (v0.361) declares the §4.8 entry RECORD:
//
//     public record DictionaryEntry<K, V>(Key: K, Value: V);
//
// spec §5.1 "Implicit conversions" (v0.361), "Nullable conversions": "For any
// type `T`, `T` implicitly converts to `T?`: for a reference type, the same
// reference viewed as nullable (§7.1); for a value type, the present-value
// wrapping (§7.2)." and "Each implicit conversion of this section also lifts to
// the nullable forms: `S?` implicitly converts to `T?` whenever `S` implicitly
// converts to `T`".
//
// spec §7.2 (v0.361): a nullable VALUE type is the tagged `{i8 hasValue; T}`
// carrier — "a present value and a `null`" — so an `int` argument at an
// `int?` slot is WRAPPED into the carrier, not stored bare.
//
// spec §7.10 (v0.361), "Generics and nullability": "`?` is idempotent under
// substitution" and "`T?` always means 'the nullable form of T', regardless of
// constraint" — so a nullable TYPE ARGUMENT is a legal argument for an
// UNCONSTRAINED type parameter: `DrainedEntry<K, V>`'s `K` carries no
// constraint (only `V` carries `where V: class`), and `DictionaryEntry<K, V>`'s
// two parameters carry none.
//
// --- THE DEFECT (MEASURED on r30-c1 588101359) -------------------------------
//
// `new DrainedEntry<int?, R>(1, new R(1))` was REFUSED:
//
//     `new DrainedEntry(…)` produced no value, so it cannot initialize this
//     local. `DrainedEntry` has no user declaration, so its CONSTRUCTOR
//     surface is exactly what the standard library documents for it: either
//     `DrainedEntry` may not be instantiated at all …, or this argument list
//     matches no documented constructor (#2974)
//
// The `lowerNew` arm that builds the §4.9 entry put the argument into the
// `{K, V}` struct only when its LLVM type ALREADY equalled the slot's. A
// nullable VALUE component's slot is the tagged `{i8 hasValue; T}` carrier and
// the argument is the BARE payload `T` (or the `null` literal), so the
// wrapping never happened: the arm declined and the #2974 gate refused a legal
// construction. The §4.8 `DictionaryEntry<K, V>` arm had the identical gap.
//
// The USER twin admits the very same shape — `new Box<int?>(1)` over
// `class Box<T>` compiles and `b.V!` reads 1 back — so the builtin must
// behave like the user declaration it stands in for.
//
// ⚠ THE ORACLE. Every row here goes through `runAotChecked`, which
// instruments the GENERATED code with ASan and arms LSan (`detect_leaks =
// 1`), so a leak row is a real leak row. A leak assertion alone cannot prove
// the absence of a use-after-free (a UAF aborts before LSan prints its
// summary, so it reads as "0 leaked"), so every leak row is paired with a
// crash-oracle row (`expectRunsClean`) that asserts the program RAN TO
// COMPLETION and printed the expected bytes.
//
// ⚠ THE READ-BACK. A nullable key is read back with `!` (the non-null
// assertion) or with `is null`: the property's type is `K` = `int?`, and
// §7's nullability gate refuses a nullable argument at a non-nullable
// parameter — `Console.WriteLine(e.Key)` is a compile error, so the row reads
// `e.Key!` instead.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// The §4.9 entry CLASS's construction, printing the key and the value.
std::string drainedProgram(const std::string& ctor,
                           const std::string& keyExpr) {
    return
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := " + ctor + ";\n"
        "    Console.WriteLine(" + keyExpr + ");\n"
        "    Console.WriteLine(e.Value.V);\n"
        "    e.Dispose();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The §4.8 entry RECORD's construction, printing both components.
std::string dictProgram(const std::string& ctor, const std::string& keyExpr,
                         const std::string& valueExpr) {
    return
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := " + ctor + ";\n"
        "    Console.WriteLine(" + keyExpr + ");\n"
        "    Console.WriteLine(" + valueExpr + ");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// A LEAK-oracle row: strict LSan armed, and the program must run clean.
void expectNoLeak(const std::string& program,
                  std::initializer_list<const char*> expected) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    for (const char* e : expected)
        BEZEL_EXPECT_TRUE(r.stdoutText.find(e) != std::string::npos);
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("byte(s) leaked") == std::string::npos);
}

// A CRASH-oracle row: the program must RUN TO COMPLETION, print `expected`,
// and exit 0.
void expectRunsClean(const std::string& program,
                     std::initializer_list<const char*> expected) {
    JitResult r = runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    for (const char* e : expected)
        BEZEL_EXPECT_TRUE(r.stdoutText.find(e) != std::string::npos);
}

}  // namespace

// ── THE REPRO ───────────────────────────────────────────────────────────────

BEZEL_TEST(builtin_entry_nullable_component_10098,
           the_repro_drained_entry_nullable_key_spec_5_1_stdlib_4_9) {
    // The issue's repro, VERBATIM (`new DrainedEntry<int?, R>(1, new R(1))`),
    // with the key READ BACK — the wrapped value must be STORED, not merely
    // accepted: the key reads 1.
    std::string program = drainedProgram(
        "new DrainedEntry<int?, R>(1, new R(1))", "e.Key!");
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n1\n");
}

BEZEL_TEST(builtin_entry_nullable_component_10098,
           the_repro_dictionary_entry_nullable_key_spec_5_1_stdlib_4_8) {
    // The issue's sibling repro (`new DictionaryEntry<int?, int>(1, 2)`), with
    // both components read back.
    std::string program = dictProgram(
        "new DictionaryEntry<int?, int>(1, 2)", "e.Key!", "e.Value");
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n2\n");
}

// ── THE `null` LITERAL ──────────────────────────────────────────────────────

BEZEL_TEST(builtin_entry_nullable_component_10098,
           a_null_key_is_stored_as_null_spec_7_3_spec_7_2) {
    // §7.3: "Assigning `null` to a non-nullable target is a compile error" —
    // so `null` is admitted at a NULLABLE component, and §7.2's carrier
    // records the ABSENCE: the key reads as null.
    std::string program = drainedProgram(
        "new DrainedEntry<int?, R>(null, new R(1))", "e.Key is null");
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n1\n");
}

// ── A NULLABLE VALUE COMPONENT ─────────────────────────────────────────────

BEZEL_TEST(builtin_entry_nullable_component_10098,
           a_nullable_value_component_is_admitted_spec_5_1_stdlib_4_8) {
    // stdlib §4.8's `DictionaryEntry<K, V>` carries NO constraint on `V`, so
    // `int?` is a legal `V` — and the value is read back through the
    // carrier's payload.
    std::string program = dictProgram(
        "new DictionaryEntry<int, int?>(1, 2)", "e.Key", "e.Value!");
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n2\n");
}

// ── THE OWNED VALUE, 200 ITERATIONS ────────────────────────────────────────

BEZEL_TEST(builtin_entry_nullable_component_10098,
           two_hundred_nullable_keys_leak_nothing_spec_28_9) {
    // 200 constructions, each with a nullable key and a fresh class value:
    // the entry OWNS the value (§4.9's `owned value: V`) and disposes it, so
    // the reference counts have to balance exactly — or this leaks.
    std::string program =
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var e := new DrainedEntry<int?, R>(i, new R(i));\n"
        "      Console.WriteLine(e.Key!);\n"
        "      Console.WriteLine(e.Value.V);\n"
        "      e.Dispose();\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectNoLeak(program, {"1", "1"});
    // The CRASH oracle on the same program — a leak row alone cannot prove
    // the absence of a use-after-free or a double free.
    expectRunsClean(program, {"1", "1"});
}
