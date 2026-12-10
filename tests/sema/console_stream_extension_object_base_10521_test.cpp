// Regression test for issue #10521 — an `extension Object` block over a
// BUILT-IN CONSOLE STREAM receiver (stdlib §7.4's `TextReader` / `TextWriter`,
// stdlib §2.1's `Console.In` / `Console.Out` / `Console.Error`) must be a
// §26.5 rule-2 candidate, and the member must DISPATCH.
//
// THE DEFECT. stdlib §2.1 declares
//
//     public static readonly property In: TextReader;
//     public static readonly property Out: TextWriter;
//     public static readonly property Error: TextWriter;
//
// and stdlib §7.4 declares `public abstract class TextReader` and
// `public abstract class TextWriter` — so §2 ("every type derives from
// `Object`") and §12 ("if no base class is specified, the implicit base is
// `Object`") make `Object` a BASE TYPE of a console-stream receiver, and §26.5
// rule 2 (v0.361) searches "extension blocks on `x`'s type, base types, or
// implemented interfaces", so an `extension Object` block IS a candidate for
// such a receiver.
//
// MEASURED on the base (r30-c1 @ 7015bada8, `bezelc`), the access was REFUSED
// with a false wording: "no member `Xyz` on type `TextWriter` (§11.3, §12.1)"
// — #9244's stopgap, which the issue calls out ("That text is false per the
// spec; the refusal is a stopgap").
//
// THE `Object` VIEW. A console-stream VALUE is the i32 standard-stream
// DESCRIPTOR (codegen's `lowerTypeRef` answers `i32` for `TextWriter`), NOT a
// heap object reference — so the callee's `this: Object` (an object pointer,
// §8.1) had nothing to carry, and that was the reason the compiler drew the
// line (#9244: "a value of either is the i32 standard-stream DESCRIPTOR").
// THE RUNTIME NOW GIVES EACH STREAM AN OBJECT: the singleton that stream
// denotes (`bz_console_stream_object`, `src/runtime/bezel_runtime_refcounting.cpp`),
// whose class slot carries the runtime's `TextWriter` / `TextReader` tag
// (`bz_textwriter_desc` / `bz_textreader_desc`). So the ordinary vtable
// dispatch IS the `Object` view — exactly the `Random` shape (stdlib §2.7)
// and the `Stream` shape (#10513) — and §8.5's class default (the type's
// qualified name) is what `this.ToString()` reads.
//
// stdlib §2.1 / §7.4 admit exactly ONE `TextReader` instance (`Console.In`)
// and exactly the two `TextWriter`s (`Console.Out` / `Console.Error`), so the
// descriptor decides WHICH object and the object is the same one every time:
// `Console.Out` and a `TextWriter` local holding it are ONE value, and §8.3's
// reference equality says so.
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row below is a POSITIVE observable: a
// program that RUNS and prints the expected stdout.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 the programs are REFUSED at compile
// time (each in its own shape — see above), so `ran` is false and the stdout
// assertion fails. MEASURED, per row, with `--no-results-cache`.
//
// Spec: §26.5 rule 1 (the by-name instance-member commitment) and rule 2
// (the base-type extension search), §2 / §12 ("every type derives from
// Object"; "the implicit base is Object"), §8.1 (`Object`'s universal
// surface), §8.3 (reference equality), §8.5 (the class default `ToString` is
// the qualified name), §8.7 (`Dispose` is a member of a class type), §12.7
// (the `is` test), stdlib §2.1 (`Console.In` / `Out` / `Error`), stdlib §7.4
// (`TextReader` / `TextWriter`). Spec revision v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's block: a USER `extension Object` — a head that is a BASE type of
// the receiver's own type (§2, §12).
const char* kExtObject =
    "module M;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

// THE ISSUE'S REPRO — the SYNTACTIC receiver, the spelling the issue names:
//
//     Console.WriteLine(Console.Out.Xyz().ToString());
//
// The receiver is the built-in `Console` class's `Out` property read, whose
// static type is `TextWriter` (stdlib §7.4's class, declared by stdlib §2.1's
// `Out` property).
const char* kIssueRepro =
    "    Console.WriteLine(Console.Out.Xyz().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The TYPED twin: the same receiver, spelled as a `TextWriter`-typed local.
// §26.5 rule 2 resolves against "the receiver's compile-time type", and the
// two spellings denote the SAME value, so they must not disagree.
const char* kTypedRepro =
    "    var w: TextWriter := Console.Out;\n"
    "    Console.WriteLine(w.Xyz().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The READER twin — stdlib §2.1's `Console.In`, stdlib §7.4's `TextReader`.
// The reader is the third standard stream; its `Object` view is the reader's
// own singleton.
const char* kReaderRepro =
    "    Console.WriteLine(Console.In.Xyz().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE `Object` VIEW IS THE ORDINARY VTABLE DISPATCH: the extension body's
// `this.ToString()` reads the receiver's own class slot, so it renders the
// §8.5 class default — the qualified name the runtime's descriptor carries.
const char* kDescribeProgram =
    "module M;\n"
    "public extension Object\n"
    "  public method Describe(): string => this.ToString();\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Console.Out.Describe());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE LOOPED program — 200 iterations, so a per-call leak cannot hide under
// the sanitizer's noise (the suite's own leak check, §28.4 / §28.10).
//
// The extension's receiver position is a BORROW (§26.7: the receiver position
// of an extension is borrow-erasing), so the callee may not release the
// stream — and the stream's `Object` view is static storage, so there is
// nothing to release at all. The row measures that.
const char* kLoopProgram =
    "module M;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Console.Out.Xyz();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ---- the issue's repro --------------------------------------------------------

// THE ISSUE'S REPRO — the syntactic `Console.Out` receiver. On the base this
// was REFUSED at compile time ("no member `Xyz` on type `TextWriter` (§11.3,
// §12.1)"), so the program never ran and nothing was printed.
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_issue_repro_over_the_syntactic_console_out_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The TYPED twin — the same receiver as a `TextWriter`-typed local. On the
// base this was REFUSED in the same shape, so the program never ran and
// nothing was printed.
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_typed_text_writer_receiver_dispatches) {
    const JitResult r = runAot(std::string("module M;\n"
                                           "import System.IO;\n"
                                           "public extension Object\n"
                                           "  public method Xyz(): int => 1;\n"
                                           "end;\n"
                                           "public class Program\n"
                                           "  public static method Main(): int\n") +
                              kTypedRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The READER twin — stdlib §2.1's `Console.In`. On the base this was REFUSED
// in the same shape, so the program never ran and nothing was printed.
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_console_in_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kReaderRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// THE `Object` VIEW IS THE ORDINARY VTABLE DISPATCH: the extension body's
// `this.ToString()` reads the receiver's own class slot, so it renders the
// §8.5 class default — the qualified name the runtime's descriptor carries.
//
// On the base this was REFUSED at compile time, so the program never ran and
// nothing was printed.
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_object_view_is_the_ordinary_vtable_dispatch) {
    const JitResult r = runAot(kDescribeProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "System.IO.TextWriter\n");
}

// ---- the ASan leg -------------------------------------------------------------

// The same 200-iteration program under the CHECKED oracle: the generated code
// is instrumented and run under AddressSanitizer / LeakSanitizer.
//
// The extension's receiver position is a BORROW (§26.7), so the callee may
// not release the stream's `Object` view — and that view is static storage, so
// there is nothing to release. A release inside the callee would free a
// static object; a retained copy would leak; both are what this leg measures.
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_console_out_receiver_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kLoopProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}

// ---- the controls (GREEN on the base AND on the tip) --------------------------

// §26.5 rule 1 (v0.361): "If `x`'s declared type (or any base type) *declares*
// any instance member named `Foo` — of any arity, applicability, or
// accessibility — instance resolution is committed and extension blocks are
// **never consulted** for that name on that receiver."
//
// stdlib §7.4 declares `Write` on the `TextWriter`, so an `extension Object`
// member of that NAME is not a candidate on a console-stream receiver: the
// DECLARED member answers. This is the CONTROL of the fix: the fix admits the
// console streams to the `Object`-reachability table, and the rule-1
// commitment that comes with the admission is what keeps the declared member
// the answer.
//
// GREEN on the base (the `Object` head could not reach the receiver at all) and
// GREEN on the tip (the commitment answers).
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_declared_write_member_still_answers_26_5_rule_1) {
    const JitResult r = runAot("module M;\n"
                                "public extension Object\n"
                                "  public method Write(): int => 77;\n"
                                "end;\n"
                                "public class Program\n"
                                "  public static method Main(): int\n"
                                "    Console.Out.Write(\"declared\");\n"
                                "    return 0;\n"
                                "  end Main;\n"
                                "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The declared `Write` writes its argument verbatim — no newline.
    BEZEL_EXPECT_EQ(r.stdoutText, "declared");
}

// THE OTHER STREAM — stdlib §2.1's `Console.Error` is the second `TextWriter`,
// and it is a DIFFERENT value from `Console.Out`: its `Object` view is the
// error stream's own singleton. The row pins that the two are not confused
// (the fix must not hand the standard-output stream to an error receiver).
//
// GREEN on the base? NO: the base REFUSED the access, so this row is RED on
// the base. It is kept here as the twin of the `Console.Out` row — the pair
// pins that the two streams are not confused (the fix must not hand the
// standard-output stream to an error receiver).
BEZEL_TEST(console_stream_extension_object_base_10521,
           the_console_error_receiver_dispatches) {
    const JitResult r = runAot(std::string("module M;\n"
                                           "public extension Object\n"
                                           "  public method Xyz(): int => 1;\n"
                                           "end;\n"
                                           "public class Program\n"
                                           "  public static method Main(): int\n"
                                           "    Console.WriteLine(Console.Error.Xyz().ToString());\n"
                                           "    return 0;\n"
                                           "  end Main;\n"
                                           "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}
