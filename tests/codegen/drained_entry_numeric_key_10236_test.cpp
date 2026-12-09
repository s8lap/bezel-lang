// Spec-derived regression test for issue #10236 — `new DrainedEntry<double, R>(5,
// new R(1))` is REFUSED by the #2974 "produced no value" gate although §5.1
// makes `int` → `double` an IMPLICIT conversion (campaign builtin-call-admission,
// lane r45-m53-drained-widen).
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
// The KEY's parameter type is the class's own type parameter `K`, so EVERY
// instantiation's K is admitted at the key position.
//
// spec §5.1 "Implicit conversions" (v0.361), the table:
//
//     | `int`   | `long`, `float`, `double`, `decimal` |
//     | `float` | `double`                             |
//
// and "Never implicit": "Between `decimal` and binary floats (`float`,
// `double`)" and "Between signed and unsigned types of the same or narrower
// width" — so the table, not a blanket "any numeric" rule, decides which
// argument reaches which slot.
//
// spec §17.7 (v0.361): "For a standard-library builtin type … the constructor
// surface is exactly what that document declares — `new T(...)` resolves only
// against a declared constructor, never against a compiler-supplied fallback."
// stdlib §4.9's surface IS `(key: K, owned value: V)`, so the declared
// argument list must resolve.
//
// --- THE DEFECT (MEASURED on r30-c1 588101359) -------------------------------
//
// `new DrainedEntry<double, R>(5, new R(1))` was REFUSED:
//
//     `new DrainedEntry(…)` produced no value, so it cannot initialize this
//     local. `DrainedEntry` has no user declaration, so its CONSTRUCTOR
//     surface is exactly what the standard library documents for it: either
//     `DrainedEntry` may not be instantiated at all …, or this argument list
//     matches no documented constructor (#2974)
//
// The `lowerNew` arm that builds the §4.9 entry converted the key argument to
// its slot ONLY when both the slot's type and the argument's type were
// INTEGER types (`ctorIntTo`), so at a `double` / `float` / `decimal` K the
// types still differed, the arm declined, and the #2974
// closed-constructor-surface gate refused a LEGAL program. The INTEGER-typed
// sibling `new DrainedEntry<long, R>(5, new R(1))` was admitted — the refusal
// was a conversion gap, not a design decision.
//
// The §4.8 sibling record has the same arm and the same gap:
// `new DictionaryEntry<double, int>(5, 3)` was refused the same way.
//
// ⚠ THE ORACLE. Every row here goes through `runAotChecked`, which
// instruments the GENERATED code with ASan and arms LSan (`detect_leaks =
// 1`), so a leak row is a real leak row. A leak assertion alone cannot prove
// the absence of a use-after-free (a UAF aborts before LSan prints its
// summary, so it reads as "0 leaked"), so every leak row is paired with a
// crash-oracle row (`expectRunsClean`) that asserts the program RAN TO
// COMPLETION and printed the expected bytes.
//
// ⚠ THE ADMITTING / REJECTING TWINS are not rows here: a `string` key at a
// `double` K stays REJECTED and an `int` key at a `double` K is ADMITTED —
// both are decided by a spec sentence, so they travel with that sentence as
// corpus candidates (`corpus-candidates/`), not as gtest rows.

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

// A program whose local is bound to the given construction, which prints the
// entry's key and the value's own field, and disposes the entry.
std::string ctorProgram(const std::string& ctor) {
    return
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := " + ctor + ";\n"
        "    Console.WriteLine(e.Key);\n"
        "    Console.WriteLine(e.Value.V);\n"
        "    e.Dispose();\n"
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

BEZEL_TEST(drained_entry_numeric_key_10236,
           the_repro_constructs_and_reads_back_the_key_spec_5_1_stdlib_4_9) {
    // The issue's repro, VERBATIM (`new DrainedEntry<double, R>(5, new R(1))`),
    // with the key READ BACK — the converted value must be STORED, not merely
    // accepted: the key reads `5`.
    std::string program = ctorProgram(
        "new DrainedEntry<double, R>(5, new R(1))");
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n1\n");
}

// ── THE OTHER §5.1 ROWS THE KEY SLOT ADMITS ────────────────────────────────

BEZEL_TEST(drained_entry_numeric_key_10236,
           a_float_key_takes_an_int_argument_spec_5_1) {
    // §5.1's table: `int` → `float` is implicit, exactly as `int` → `double`.
    std::string program = ctorProgram(
        "new DrainedEntry<float, R>(5, new R(1))");
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n1\n");
}

BEZEL_TEST(drained_entry_numeric_key_10236,
           a_decimal_key_takes_an_int_argument_spec_5_1) {
    // §5.1's table: `int` → `decimal` is implicit too. The key is read back
    // through a COMPARISON against a `decimal` literal, because the decimal
    // slot is the 16-byte decimal struct rather than a scalar.
    std::string program =
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := new DrainedEntry<decimal, R>(5, new R(1));\n"
        "    Console.WriteLine(e.Key = 5m);\n"
        "    Console.WriteLine(e.Value.V);\n"
        "    e.Dispose();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n1\n");
}

// ── THE §4.8 SIBLING, THE SAME ARM AND THE SAME GAP ───────────────────────

BEZEL_TEST(drained_entry_numeric_key_10236,
           the_sibling_record_entry_takes_the_widened_component_spec_5_1) {
    // stdlib §4.8: `public record DictionaryEntry<K, V>(Key: K, Value: V);` —
    // the same `{K, V}` struct and the same `lowerNew` arm, so the same §5.1
    // widening applies to its components. BOTH components are widened here
    // (the key to a `double`, the value to a `double`), and both are read
    // back.
    std::string program =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var e := new DictionaryEntry<double, double>(5, 3);\n"
        "    Console.WriteLine(e.Key);\n"
        "    Console.WriteLine(e.Value);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n3\n");
}

// ── THE OWNED VALUE, 200 ITERATIONS ────────────────────────────────────────

BEZEL_TEST(drained_entry_numeric_key_10236,
           two_hundred_widened_keys_leak_nothing_spec_28_9) {
    // 200 constructions, each with a widened numeric key and a fresh class
    // value: the entry OWNS the value (§4.9's `owned value: V`) and disposes
    // it, so the reference counts have to balance exactly — or this leaks.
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
        "      var e := new DrainedEntry<double, R>(i, new R(i));\n"
        "      Console.WriteLine(e.Key);\n"
        "      Console.WriteLine(e.Value.V);\n"
        "      e.Dispose();\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    expectNoLeak(program, {"5", "1"});
    // The CRASH oracle on the same program — a leak row alone cannot prove
    // the absence of a use-after-free or a double free.
    expectRunsClean(program, {"5", "1"});
}
