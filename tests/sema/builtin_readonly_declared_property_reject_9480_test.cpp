// Regression tests for issue #9480 — an assignment to a built-in head's
// READ-ONLY DECLARED property (stdlib §4.4 `Array<T>.Count`, §2.5
// `DateTime.Year`, §9.8 `Range<T>.Start`, §3.2 `Encoding.UTF8`, §8.1
// `Stopwatch.Elapsed`, …) COMPILED with only an `internal:` warning, and the
// store was silently dropped.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// Every one of those properties is declared `readonly` by the stdlib, so
// none of them is an assignable location:
//
//   stdlib §4.4  `Array<T>`   public pure readonly property Count: int;
//                                 public pure readonly property Capacity: int;
//   stdlib §2.5  `DateTime`   public readonly property Year: int;
//   stdlib §9.8  `Range<T>`   public readonly property Start: T?;
//   stdlib §3.2  `Encoding`   public static readonly property UTF8: Encoding;
//   stdlib §8.1  `Stopwatch`  public readonly property Elapsed: TimeSpan;
//
// Language spec §23.3 (v0.360) makes a property with no setter read-only
// ("A read-only property in block form omits `set`"), and §17.6 (v0.360)
// adds "Read-only locations cannot be incremented."  So each of these writes
// must be rejected, as #9214 / #9250 / #9271 / #9272 / #9392 / #9393 already
// do for their own heads.
//
// THE DEFECT (MEASURED on the base r30-c1 (`769a686a7`), `bezelc -c`):
//
//     var a := new Array<int>(3);
//     a.Count := 5;
//       -> exit 0, one diagnostic:
//          "internal: assignment target lvalue address failed to resolve
//           (store dropped — target retains its previous value) — #4045"
//
// and the same for `d.Year := 2000;` on a `DateTime` and `r.Start := 1;` on
// a `Range<int>`.  I.e. a SILENT ACCEPTANCE: the store was DROPPED and the
// program RAN.
//
// THE FIX. `ExprTC::checkPropertyWriteTarget` (src/sema/ExprTypecheck.cpp)
// now runs the write-target check on EVERY built-in head's DECLARED get-only
// property, keyed on `common::isBuiltinReadOnlyDeclaredProperty` — the
// stdlib's own DECLARATION TABLE (which member the head declares) plus the
// row's `isReadonly` bit (how the stdlib spells it).  #9393 introduced that
// predicate for the `Stream` family alone; #9480 WIDENS it to every head in
// the table, because the question is the stdlib's own MARKING and not the
// head's membership.
//
// Every rejection below asserts on diagnostic TEXT, never on the coarse "did
// not run" signal: runAot's WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash.  Each row therefore pairs `failedAtCompileTimeWithRealLocation`
// (the house discriminator for "the driver rejected the program at compile
// time, with a real source location, and not a crash / timeout / signal") with
// an assertion on the SPECIFIC diagnostic, and that the diagnostic is an
// ERROR (not the `internal:` #4045 warning the base produced).
//
// Spec: stdlib §4.4 / §2.5 / §9.8 / §3.2 / §8.1 (the declarations), language
// spec §23.3 (the read-only-property rule), §23.1 (a `readonly`
// auto-property's assignable context), §17.6 ("Read-only locations cannot be
// incremented"), §6.6 (the compound-assignment family), §2.3 / §2.7 rule 1
// (the shadowing of an always-available name). Spec revision v0.360.
//
// Model: none — the spec decides the case (the stdlib's declarations +
// §23.3).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §4.4's `Array<T>` — the issue's own program.
const char* kArrayInt =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var a := new Array<int>(3);\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §2.5's `DateTime`.
const char* kDateTime =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var d := new DateTime(2020, 1, 1);\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §9.8's `Range<T>` — the `..` operator is the spelling.
const char* kRangeInt =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var r := 1..5;\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §3.2's `Encoding` — a STATIC readonly property.
const char* kEncoding =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §8.1's `Stopwatch`.
const char* kStopwatch =
    "module P; import System; import System.Diagnostics;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var sw := new Stopwatch();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A USER type that declares a WRITABLE `Count` — the twin of the built-in
// `Array<T>.Count` rejection (§2.3: the always-available names are
// shadowable, and a user's OWN members answer).
const char* kUserClassSettableCount =
    "module P; import System;\n"
    "public class Holder\n"
    "  private _c: int := 0;\n"
    "  public property Count: int\n"
    "    get => _c;\n"
    "    set => _c := value;\n"
    "  end Count;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var h := new Holder();\n"
    "    h.Count := 5;\n"
    "    Console.WriteLine(h.Count);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §6.4's SETTABLE stdlib property — `Atomic<T>.Value` is declared
// WITH a `set` accessor, so it is NOT a read-only property and a write to it
// is admitted.
const char* kAtomicValue =
    "module P; import System; import System.Threading;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var a := new Atomic<int>(5);\n"
    "    a.Value := 7;\n"
    "    Console.WriteLine(a.Value);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string with(const char* tmpl, const char* stmt) {
    std::string out(tmpl);
    const std::string needle = "%s";
    const size_t at = out.find(needle);
    if (at != std::string::npos) out.replace(at, needle.size(), stmt);
    return out;
}

// The rejection every row below asserts: the driver rejected the program at
// compile time (a real source location, not a crash / timeout / signal), and
// the diagnostic is the SPECIFIC one.
bool rejectedWith(const char* tmpl, const char* stmt,
                  std::initializer_list<const char*> needles) {
    auto r = runAot(with(tmpl, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const char* n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

// The needles of the ASSIGNMENT spelling (§23.3).
const std::initializer_list<const char*> kAssignNeedles = {
    "assign to", "read-only property", "no setter", "23.3"};

// The needles of the INCREMENT spelling (§17.6).
const std::initializer_list<const char*> kIncrementNeedles = {
    "increment/decrement", "read-only property", "no setter", "17.6",
    "23.3"};

}  // namespace

// stdlib §4.4 + §23.3: `Array<T>.Count` is a `pure readonly` property, so
// the write is rejected with the ordinary read-only-property diagnostic.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           array_count_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kArrayInt, "a.Count := 5;", kAssignNeedles));
}

// §6.6: the compound family (`x op= e` is `x := x op e`) reaches the same
// write-target check and takes the same rejection.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           array_count_compound_assignment_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(kArrayInt, "a.Count += 1;", kAssignNeedles));
}

// §17.6: "Read-only locations cannot be incremented."  The increment spelling
// of the same write reaches the same check (the `incOp` argument of the
// shared check) and is rejected with the increment wording.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           array_count_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(kArrayInt, "a.Count++;", kIncrementNeedles));
}

// stdlib §2.5 + §23.3: `DateTime.Year` is a `readonly` property.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           datetime_year_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kDateTime, "d.Year := 2000;", kAssignNeedles));
}

// stdlib §9.8 + §23.3: `Range<T>.Start` is a `readonly` property.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           range_start_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kRangeInt, "r.Start := 1;", kAssignNeedles));
}

// stdlib §3.2 + §23.3: `Encoding.UTF8` is a `static readonly` property.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           encoding_utf8_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kEncoding, "Encoding.UTF8 := Encoding.UTF16;",
                     kAssignNeedles));
}

// stdlib §8.1 + §23.3: `Stopwatch.Elapsed` is a `readonly` property.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           stopwatch_elapsed_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStopwatch, "sw.Elapsed := new TimeSpan(0, 0, 1);",
                     kAssignNeedles));
}

// §2.3 / §2.7 rule 1 + §23.3: a USER type that declares a WRITABLE `Count`
// keeps it — the always-available names are shadowable, so a user's own
// declaration wins the name and its own members answer.  This row is a
// boundary control: it is red under the plausible wrong fix that keys on the
// head name without the `isUserDeclaredTypeSym` discriminator.
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           user_writable_count_stays_admitted_spec_2_3) {
    auto r = runAot(kUserClassSettableCount);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// stdlib §6.4 + §23.3: `Atomic<T>.Value` is declared WITH a `set` accessor,
// so it is NOT a read-only property and a write to it is admitted.  This row
// is a boundary control: it is red under the plausible wrong fix that refuses
// EVERY declared property of a built-in head (the stdlib's own marking, not
// the head's membership, is what decides).
BEZEL_TEST(builtin_readonly_declared_property_reject_9480,
           atomic_value_write_stays_admitted_spec_6_4) {
    auto r = runAot(kAtomicValue);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The store LANDS: §6.4 declares `Value` with a `set` accessor, so it is
    // an ordinary writable location (MEASURED: the program prints 7).
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}
