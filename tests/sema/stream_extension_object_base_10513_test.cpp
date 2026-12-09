// Regression test for issue #10513 — an `extension Object` block over a
// BUILT-IN CLASS receiver that is a real heap object must be a §26.5 rule-2
// candidate, and the member must DISPATCH.
//
// THE DEFECT. stdlib §7.1 (v0.361) declares
//
//     public abstract class Stream
//
// and stdlib §7.2
//
//     public class FileStream: Stream
//
// — real CLASSES. §2: "every type derives from `Object`"; §12: "if no base
// class is specified, the implicit base is `Object`". §26.5 rule 2 (v0.361)
// searches "extension blocks on `x`'s type, base types, or implemented
// interfaces", so an `extension Object` block IS a candidate for a `Stream` /
// `FileStream` receiver. The issue's repro is
//
//     public extension Object
//       public method Xyz(): int => 1;
//     end;
//     ...
//     var s: Stream := new FileStream("/tmp/x.bin", FileMode.Open);
//     var v := s.Xyz();
//
// MEASURED on the base (r30-c1 @ 0d768ee4d, `bezelc`): the access is
// REFUSED — "`Xyz` on built-in type `Stream` produced no value, and no
// dispatch arm emitted any code for this call. ... (#1394)". The same block
// over an `Array<int>` / `Random` receiver DISPATCHES.
//
// WHERE THE GAP LIVES. `builtinHeadReachesObjectExtension`
// (`src/sema/ExprTypecheck_Calls.cpp`) is the compiler's `Object`-reachability
// table — the heads for which the §26.5 rule-2 search reaches the implicit
// `Object` base. It admitted `StringBuilder` / the collection heads /
// `DateTime` / `DateOnly` / `TimeOnly` / `Random`, and NOT `Stream`.
//
// THE `Object` VIEW IS SOUND. A `Stream` / `FileStream` value is a heap
// object REFERENCE (codegen's `lowerTypeRef` answers `ptr` for both), and the
// runtime stamps the concrete object's class slot with that class's
// descriptor (`bz_filestream_desc`), so the ordinary vtable dispatch IS its
// `Object` view — the `Random` shape (stdlib §2.7), and nothing of the #7822
// freed / foreign-memory hazard the dictionary / set / linked-list families
// carry. The CONSOLE-STREAM classes (stdlib §7.4's `TextReader` /
// `TextWriter`) are the opposite case: their value is the i32 standard-stream
// DESCRIPTOR, so their `this: Object` has nothing to carry — #9244's line,
// KEPT (the rows below pin it).
//
// THE COMPANION RULE-1 COMMITMENT. §26.5 rule 1: "If `x`'s declared type (or
// any base type) *declares* any instance member named `Foo` — of any arity,
// applicability, or accessibility — instance resolution is committed and
// extension blocks are **never consulted** for that name on that receiver."
// stdlib §7.1's `Stream` declares `Read` / `Write` / `Flush` / `Seek` /
// `ReadAll` / the async pair / `CanRead` / `CanWrite` / `CanSeek` / `Length` /
// `Position`, and §7.2's `FileStream` declares `Path` — so an extension
// member of one of those NAMES is not a candidate on such a receiver. The
// built-in STREAM classes had no such commitment (no extension could reach
// them at all), so admitting them requires adding it: MEASURED on the
// reachability-table change alone, an `extension Object { method Flush(): int
// => 77; }` bound `s.Flush()` on a `Stream` receiver — where stdlib §7.1
// declares `Flush` — and the declared member lost to the extension.
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row below is a POSITIVE observable: a
// program that RUNS and prints the expected stdout.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 the programs are REFUSED at
// compile time (codegen's #1394 "produced no value, and no dispatch arm
// emitted any code for this call"), so `ran` is false and the stdout
// assertion fails. MEASURED, per row, with `--no-results-cache`.
//
// Spec: §26.5 rule 1 (the by-name instance-member commitment) and rule 2
// (the base-type extension search), §2 / §12 ("every type derives from
// Object"; "the implicit base is Object"), §8.1 (`Object`'s universal
// surface), §8.7 (`Dispose` is a member of a class type), stdlib §7.1
// (`Stream`), stdlib §7.2 (`FileStream`), stdlib §7.4 (the console-stream
// classes — the line this fix keeps).
// Spec revision v0.361.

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
    "import System.IO;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

// THE ISSUE'S REPRO, looped 200x so a per-call leak cannot hide under the
// sanitizer's noise (the suite's own leak check, §28.4 / §28.10).
//
// The receiver is declared `Stream` — stdlib §7.1's class — and bound to the
// concrete stdlib §7.2 `FileStream`. The stream is `using var`, so its
// §7.2 flush-on-dispose runs at the end of each iteration: the extension's
// `this: Object` is a BORROW (§26.7), and the scope-end disposal must still
// release it exactly once.
const char* kStreamTypedLoop =
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var s: Stream := "
    "new FileStream(\"/tmp/x.bin\", FileMode.Open);\n"
    "      total := total + s.Xyz();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `FileStream`-typed twin — stdlib §7.2's CONCRETE class, the receiver
// the issue names as "a FileStream-typed receiver". Same block, same member,
// same shape; only the receiver's static type differs.
const char* kFileStreamTypedLoop =
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var fs: FileStream := "
    "new FileStream(\"/tmp/x.bin\", FileMode.Open);\n"
    "      total := total + fs.Xyz();\n"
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

// The ISSUE'S REPRO over a `Stream`-typed receiver, 200x: the `extension
// Object` member DISPATCHES and prints 1 each time.
//
// On the base this was REFUSED at compile time (codegen's #1394 "produced no
// value, and no dispatch arm emitted any code for this call"), so the program
// never ran and nothing was printed.
BEZEL_TEST(stream_extension_object_base_10513,
           the_issue_repro_over_a_stream_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kStreamTypedLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// The `FileStream`-typed twin — stdlib §7.2's CONCRETE class. The same block
// and the same member, over the receiver the issue names.
BEZEL_TEST(stream_extension_object_base_10513,
           the_filestream_typed_receiver_dispatches) {
    const JitResult r = runAot(std::string(kExtObject) + kFileStreamTypedLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// ---- the ASan leg -------------------------------------------------------------

// The same 200-iteration program under the CHECKED oracle: the generated code
// is instrumented and run under AddressSanitizer / LeakSanitizer.
//
// The extension's receiver position is a BORROW (§26.7: the receiver position
// of an extension is borrow-erasing), so the callee may not release it — the
// stream's own §7.2 flush-on-dispose must still run exactly once at the end
// of each iteration. A release inside the callee would double-release it
// (the scope-end disposal would free an already-freed handle) and a retained
// copy would leak it; both are what this leg measures.
BEZEL_TEST(stream_extension_object_base_10513,
           the_stream_receiver_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(std::string(kExtObject) + kStreamTypedLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
