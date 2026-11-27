// Regression tests for issue #9393 — an assignment to a READ-ONLY declared
// property of the `Stream` family (stdlib §7.1 `Stream`, §7.2 `FileStream`)
// COMPILED with only an `internal:` warning, and the store was silently
// dropped.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// stdlib §7.1 (v0.360) declares, on `Stream`:
//
//   public abstract readonly property CanRead: bool;
//   public abstract readonly property CanWrite: bool;
//   public abstract readonly property CanSeek: bool;
//   public abstract readonly property Length: long;
//   public abstract property Position: long;          // NO `readonly`
//
// stdlib §7.2 (v0.360) declares, on `FileStream` (which inherits §7.1's
// five):
//
//   public readonly property Path: string;
//
// EVERY one of those declarations but `Position` is a `readonly` property —
// GET-ONLY, so no setter exists and the property is NOT an assignable
// location: language spec §23.3 (v0.360) makes a property with no setter
// read-only ("A read-only property in block form omits `set`"), and §17.6
// (v0.360) adds "Read-only locations cannot be incremented."  `Position` is
// declared WITHOUT `readonly`, so a write to it is NOT a read-only-property
// violation and stays admitted.
//
// THE DEFECT (MEASURED on the base r30-c1 (`4e63ae00e`), `bezelc -c`):
//
//     using var st := new FileStream("/tmp/x.txt", FileMode.Create);
//     st.Length := 3;
//       -> exit 0, one diagnostic:
//          "internal: assignment target lvalue address failed to resolve
//           (store dropped — target retains its previous value) — #4045"
//
// i.e. a SILENT ACCEPTANCE: the store was DROPPED and the program ran.  The
// INCREMENT spelling (`st.Length++`) produced NO diagnostic at all, and the
// same held for `CanRead` / `CanWrite` / `CanSeek` / `Path`.
//
// THE FIX. `ExprTC::checkPropertyWriteTarget` (src/sema/ExprTypecheck.cpp)
// now runs the same write-target check on the `Stream` family, keyed on
// `common::isBuiltinReadOnlyDeclaredProperty` — the stdlib's own DECLARATION
// TABLE (which member the head declares) plus the row's `isReadonly` bit
// (how the stdlib spells it).  So `Position` is admitted and every other
// declared member of the family is refused.
//
// Every rejection below asserts on diagnostic TEXT, never on the coarse "did
// not run" signal: runAot's WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash.  Each row therefore pairs `failedAtCompileTimeWithRealLocation`
// (the house discriminator for "the driver rejected the program at compile
// time, with a real source location, and not a crash / timeout / signal") with
// an assertion on the SPECIFIC diagnostic, and that the diagnostic is an ERROR
// (not the `internal:` #4045 warning the base produced).
//
// Spec: stdlib §7.1 / §7.2 (the `Stream` family's declarations), language
// spec §23.3 (the read-only-property rule), §23.1 (a `readonly`
// auto-property's assignable context), §17.6 ("Read-only locations cannot be
// incremented"), §6.6 (the compound-assignment family), §2.3 / §2.7 rule 1
// (the shadowing of an always-available name). Spec revision v0.360.
//
// Model: none — the spec decides the case (stdlib §7.1 / §7.2 + §23.3).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/test_data_paths.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §7.2's `FileStream` — the issue's own program.
const char* kFileStream =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var st := new FileStream(\"/tmp/bezel-9393.txt\", FileMode.Create);\n"  // 5230-allow: compile-time reject only; the program is never run, so the path is never opened
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §7.1's `Stream` as the receiver's DECLARED type — the abstract base
// §7.2's `FileStream` inherits.
const char* kStreamTyped =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var st: Stream := new FileStream(\"/tmp/bezel-9393.txt\", FileMode.Create);\n"  // 5230-allow: compile-time reject only; the program is never run, so the path is never opened
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A USER class that shadows the stdlib's `Stream` (§2.3) and declares a
// WRITABLE `Length`.
const char* kUserStreamClass =
    "module P; import System;\n"
    "public class Stream\n"
    "  private _n: int := 0;\n"
    "  public property Length: int\n"
    "    get => _n;\n"
    "    set => _n := value;\n"
    "  end Length;\n"
    "end Stream;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var st := new Stream();\n"
    "    st.Length := 5;\n"
    "    st.Length++;\n"
    "    Console.WriteLine(st.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §7.1's WRITABLE `Position` — declared WITHOUT `readonly`, so a write
// to it is not a read-only-property violation.
const char* kStreamPosition =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var st := new FileStream(\"@DATA@/bezel-9393-position.txt\", FileMode.Create);\n"
    "    st.Position := 5;\n"
    "    Console.WriteLine(st.Position);\n"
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

// stdlib §7.1 + §23.3: `Stream.Length` is a `readonly` property, so the write
// is rejected with the ordinary read-only-property diagnostic.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.Length := 3;", kAssignNeedles));
}

// stdlib §7.1 + §23.3: the same rule on the ABSTRACT BASE as the receiver's
// declared type (`FileStream` inherits §7.1's five properties).
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           stream_typed_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kStreamTyped, "st.Length := 3;", kAssignNeedles));
}

// §6.6: the compound family (`x op= e` is `x := x op e`) reaches the same
// write-target check and takes the same rejection.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_length_compound_assignment_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.Length += 1;", kAssignNeedles));
}

// §17.6: "Read-only locations cannot be incremented."  The increment spelling
// of the same write reaches the same check (the `incOp` argument of the
// shared check) and is rejected with the increment wording.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_length_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.Length++;", kIncrementNeedles));
}

// stdlib §7.1 + §23.3: `CanRead` is a `readonly` property too.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_canread_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.CanRead := true;", kAssignNeedles));
}

// stdlib §7.1 + §23.3: `CanWrite` is a `readonly` property too.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_canwrite_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.CanWrite := true;", kAssignNeedles));
}

// stdlib §7.1 + §23.3: `CanSeek` is a `readonly` property too.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_canseek_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.CanSeek := true;", kAssignNeedles));
}

// stdlib §7.2 + §23.3: `FileStream.Path` is a `readonly` property too.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           filestream_path_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kFileStream, "st.Path := \"x\";", kAssignNeedles));
}

// §2.3 / §2.7 rule 1 + §23.3: a USER class that shadows the stdlib's
// `Stream` keeps its own WRITABLE `Length` — the always-available names are
// shadowable, so the user's declaration wins the name and its own members
// answer.  This row is a boundary control: it is red under the plausible
// wrong fix that keys on the head name without the `isUserDeclaredTypeSym`
// discriminator.
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           user_writable_stream_length_stays_admitted_spec_2_3) {
    auto r = runAot(kUserStreamClass);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("6\n"));
}

// stdlib §7.1 + §23.3: `Position` is declared WITHOUT `readonly`, so it is
// WRITABLE and a write to it is NOT a read-only-property violation.  This row
// is a boundary control: it is red under the plausible wrong fix that refuses
// EVERY declared property of the family (the stdlib's own marking, not the
// head's membership, is what decides).
BEZEL_TEST(builtin_readonly_stream_property_reject_9393,
           stream_position_write_stays_admitted_spec_7_1) {
    auto r = runAot(bezel::test::spliceDataPaths(kStreamPosition, "bezel-9393-position"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The store LANDS: §7.1 declares `Position` without `readonly`, so it is
    // an ordinary writable location (MEASURED: the program prints 5).
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}
