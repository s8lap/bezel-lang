// Regression test for issue #10519 — a string LOCAL argument to
// `Console.Out?.WriteLine(s)` (the `?.` spelling of a built-in console stream
// member) LEAKED once per call, where the byte-identical `.` spelling is
// clean.
//
// THE DEFECT. The built-in console stream property read (`Console.Out`) is
// left UNTYPED outside a call-argument position (stdlib §2.1's rule — sema's
// `consoleStreamArgumentType`), so the console's own dispatch is SYNTACTIC:
// the `.` spelling's lowering recognises the receiver by its SHAPE
// (`Emitter::tryLowerConsoleCall` → `syntacticConsoleWriterFd`), and sema's
// admission check recognises it by its SHAPE too.
//
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs the
// access." The `?.` spelling therefore PERFORMS the same access the `.`
// spelling performs — and fix #9255 made the `?.` spelling share the `.`
// spelling's OWN lowering (`tryLowerConsoleCall`), so the write itself, the
// stream it goes to and the argument's rendering are all the `.` spelling's.
//
// But the ESCAPE decision did not follow the lowering.
//
// THE ROOT CAUSE. One predicate decides whether the console's ONE argument
// position is a CALL-BOUNDED BORROW (the console renders the argument and
// writes its bytes; it never stores, retains or otherwise extends the
// argument's lifetime) or an ESCAPE:
// `isConsoleNonRetainingArg` (src/codegen/LlvmBackend_Setup.cpp), shared by
// the string escape walk (`StringEscapeWalker::walkCallArgs`) and the box
// escape walk (`BoxEscapeWalker::walkArgs`). An ESCAPE suppresses the
// CALLER's own scope-end release of the argument (the conservative
// leak-over-UAF direction).
//
// That predicate recognized ONLY the `.` spelling: it required the callee to
// be an `ast::MemberAccessExpr`. The `?.` spelling's callee is an
// `ast::NullCondMemberExpr` (A.7), and the `!` spelling's receiver is an
// `ast::PostfixBangExpr` under the MemberAccessExpr (§7.8's wrapper, which is
// TRANSPARENT). So both spellings fell through to "ESCAPE": the caller's
// scope-end release was never armed, and the argument's reference leaked once
// per call.
//
// MEASURED on the base (r30-c1 @ 21296377f), `bezelc --sanitize=address`
// (LeakSanitizer), the issue's own program:
//
//     module P;
//     public class Program
//       public static method Main()
//         for var i in 0..<200 do
//           var s := $"item{i}";
//           Console.Out?.WriteLine(s);
//         end;
//       end Main;
//     end Program;
//
// ⇒ "SUMMARY: AddressSanitizer: 7890 byte(s) leaked in 400 allocation(s)."
// — one `bz.string` header (32 B) and one data buffer per iteration. The
// byte-identical `.` spelling leaks NOTHING.
//
// The IR agrees: the ONLY difference between the two programs' emitted LLVM
// IR is the `.` spelling's scope-end release of the local —
//
//     %str.rel = load ptr, ptr %0, align 8
//     call void @bz_string_release(ptr %str.rel)
//
// — which the `?.` spelling does not have.
//
// §28.3 (v0.361) *A callee that stores a plain argument*: "A non-`owned`
// argument position is a borrowing use whatever the callee's body does with
// the parameter, and the temporary's disposal at its boundary does not depend
// on that body." stdlib §2.1 declares `Console.WriteLine(value: Object)` with
// NO `owned` marker, so the argument position is a BORROW and the CALLER
// keeps the obligation — the caller's scope-end release must run. §28.9
// (v0.361) makes the runtime-managed `string`'s reference "released exactly
// once".
//
// THE FIX (one predicate, one classifier). `isConsoleNonRetainingArg` now
// reads the receiver of ALL THREE spellings of the console writer — `.`,
// `?.` and `!` — and recognizes the syntactic console stream facets through
// the ONE classifier the lowerings use (`syntacticConsoleWriterFd`,
// src/codegen/LlvmBackend_Console.hpp), which already unwraps the §7.8
// postfix-`!` wrapper. So the escape decision and the lowering stay in
// lockstep: the three spellings of ONE member may not disagree about the
// argument's ownership (§7.5 / §7.8).
//
// ORACLE. `runAot` / `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). The rows assert the
// program's EXACT stdout and its exit code, and the leak rows assert that
// LeakSanitizer counted nothing. The loop is 200 iterations because a
// one-shot repro can hide under the sanitizer's noise.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 each of these programs leaked, so
// the harness's sanitizer branch set `exitCode = -1`, left `ran` false and
// reported the LeakSanitizer output as a diagnostic — every row below
// therefore fails on the base on all three of its assertions. MEASURED per
// row, with `--no-results-cache`; see the commit body.
//
// THE `Console.Error` TWIN writes to the standard ERROR stream, so its
// stdout is empty — the row asserts the empty stdout, the exit code and the
// absence of a leak.
//
// THE `Console.Out!` ROW is the SAME defect in the `!` spelling: §7.8's
// wrapper is transparent, so `Console.Out!.WriteLine(s)` is the same access
// as `Console.Out.WriteLine(s)` — and it leaked the same 7890 byte(s) in 400
// allocation(s) on the base (fix #10518 recorded it as a residual).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro — a string LOCAL passed to the `?.` spelling of
// the console writer, 200 times. The local is a `+1` producer (§4.6 / §28.9:
// an interpolated string mints a fresh reference), so the CALLER owns it and
// must discharge it at the end of its scope.
const char* kIssueRepro = R"BZL(
module P;
public class Program
  public static method Main()
    for var i in 0..<200 do
      var s := $"item{i}";
      Console.Out?.WriteLine(s);
    end;
  end Main;
end Program;
)BZL";

// The `Console.Error` twin — the same access on the standard ERROR stream.
const char* kConsoleErrorLocal = R"BZL(
module P;
public class Program
  public static method Main()
    for var i in 0..<200 do
      var s := $"item{i}";
      Console.Error?.WriteLine(s);
    end;
  end Main;
end Program;
)BZL";

// The `Write(value: string)` overload — stdlib §7.4: "its `Write` members
// write no terminator". The same access, the same leak.
const char* kWriteLocal = R"BZL(
module P;
public class Program
  public static method Main()
    for var i in 0..<200 do
      var s := $"item{i}";
      Console.Out?.Write(s);
    end;
  end Main;
end Program;
)BZL";

// The `!` (null-forgiving) spelling — §7.8: "`x!` asserts non-nullness …
// The result is the non-nullable form of the expression", so `Console.Out!`
// IS `Console.Out` and the access is the SAME one.
const char* kBangLocal = R"BZL(
module P;
public class Program
  public static method Main()
    for var i in 0..<200 do
      var s := $"item{i}";
      Console.Out!.WriteLine(s);
    end;
  end Main;
end Program;
)BZL";

// The BOX twin — an `Object`-typed local holding a BOXED record (§8.6
// *Boxing*), passed through the same `?.` spelling. The box is the local's
// own reference and the local's scope-end release is what discharges it
// (§28.9); the issue records this shape as "leaks 24 bytes" per call.
const char* kBoxedRecordLocal = R"BZL(
module P;
record Point(X: int, Y: int);
public class Program
  public static method Main()
    for var i in 0..<200 do
      var p := new Point(1, 2);
      var o: Object := p;
      Console.Out?.WriteLine(o);
    end;
  end Main;
end Program;
)BZL";

// The stdout the issue's repro must produce: one line per iteration.
std::string expectedItems() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "item" + std::to_string(i) + "\n";
    return out;
}

// The `Write` overload writes NO terminator, so the lines run together.
std::string expectedItemsNoTerminator() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "item" + std::to_string(i);
    return out;
}

// The `Console.Error` twin writes to the standard ERROR stream, so stdout is
// empty.
std::string expectedEmpty() { return ""; }

// The box twin renders the record (§9.1's synthesized listing) on stdout.
std::string expectedPoints() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "Point(X: 1, Y: 2)\n";
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ── The issue's literal repro ───────────────────────────────────────────────
//
// §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
// access." The receiver is stdlib §2.1's `public static readonly property
// Out: TextWriter` — never null — so the access always happens and the
// argument is a CALL-BOUNDED BORROW whose disposal stays the CALLER's
// (§28.3 *A callee that stores a plain argument* / §28.9).
//
// On the base this program leaked 7890 byte(s) in 400 allocation(s): the
// local's scope-end release was never armed.
BEZEL_TEST(console_stream_nullcond_local_arg_leak_10519,
           null_conditional_string_local_argument_is_released_28_9) {
    auto r = runAotChecked(kIssueRepro);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedItems());
    assertNoLeak(r);
}

// ── The `Console.Error` twin ────────────────────────────────────────────────
//
// stdlib §2.1 declares `Error` exactly as it declares `Out` — a
// `static readonly` property of the NON-NULLABLE type `TextWriter` — so the
// `?.` spelling of a member on it is the same access, and the argument's
// disposal is the caller's there too.
//
// The write goes to the standard ERROR stream, so stdout is EMPTY; the row
// asserts the empty stdout, the exit code and the absence of a leak.
//
// On the base this program leaked 7890 byte(s) in 400 allocation(s).
BEZEL_TEST(console_stream_nullcond_local_arg_leak_10519,
           null_conditional_string_local_argument_on_console_error_is_released_28_9) {
    auto r = runAotChecked(kConsoleErrorLocal);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedEmpty());
    assertNoLeak(r);
}

// ── The `Write(value: string)` overload ─────────────────────────────────────
//
// stdlib §7.4: "`TextWriter`'s `WriteLine` members write the argument
// followed by `Environment.NewLine`, and its `Write` members write no
// terminator." The overload is a different member of the same surface, and
// its argument position is the same BORROW.
//
// On the base this program leaked 7890 byte(s) in 400 allocation(s).
BEZEL_TEST(console_stream_nullcond_local_arg_leak_10519,
           null_conditional_write_string_local_argument_is_released_28_9) {
    auto r = runAotChecked(kWriteLocal);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedItemsNoTerminator());
    assertNoLeak(r);
}

// ── The `!` (null-forgiving) spelling ───────────────────────────────────────
//
// §7.8: "`x!` asserts non-nullness … The result is the non-nullable form of
// the expression", and §26.5 rule 2 reads the member of a postfix-`!`
// receiver "at its underlying non-nullable type" — so `Console.Out!` IS
// `Console.Out` and the access is the SAME one. Fix #10518 made the `!`
// spelling PERFORM the write; this row pins that the argument's disposal is
// the caller's there too.
//
// On the base this program leaked 7890 byte(s) in 400 allocation(s) — the
// same count as the `?.` spelling.
BEZEL_TEST(console_stream_nullcond_local_arg_leak_10519,
           null_forgiving_string_local_argument_is_released_28_9) {
    auto r = runAotChecked(kBangLocal);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedItems());
    assertNoLeak(r);
}

// ── The BOX twin ────────────────────────────────────────────────────────────
//
// §8.6 *Boxing*: a record handed to an `Object` parameter is boxed, and the
// box is a runtime-managed reference the `Object` local owns (§28.9). The
// console renders it and writes the text — it stores nothing — so the box's
// discharge is the LOCAL's scope-end release, exactly as the string local's
// is. The issue records this shape as "leaks 24 bytes" per call.
//
// On the base this program leaked 4800 byte(s) in 200 allocation(s).
BEZEL_TEST(console_stream_nullcond_local_arg_leak_10519,
           null_conditional_boxed_record_local_argument_is_released_28_9) {
    auto r = runAotChecked(kBoxedRecordLocal);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedPoints());
    assertNoLeak(r);
}

// The `.` spelling — the CONTROL the `?.` rows are measured against — is a
// base-GREEN row, so it is NOT a gtest row (a green-on-base row pins
// nothing): it is the conformance-corpus case
// `s7_5_CAND4` (the `.` spelling's twin of the `?.` spelling's case
// `s7_5_CAND1`), in this lane's probe directory under `corpus-candidates/`.
// The producer twin (`s7_5_CAND2`) and the int-argument twin (`l2_1_CAND3`)
// are there too.
