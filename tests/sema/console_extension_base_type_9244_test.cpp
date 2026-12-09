// Regression test for issue #9244 — an EXTENSION over a BASE type of the
// built-in console stream must not be ADMITTED-and-DROPPED: §26.5 rule 2's
// search either supplies the name (and the member is dispatched) or it does
// not (and the access is a compile error at the name).
//
// THE DEFECT. stdlib §2.1 (v0.361) declares
//
//     public static readonly property In: TextReader;
//     public static readonly property Out: TextWriter;
//     public static readonly property Error: TextWriter;
//
// and §26.5 rule 2 (v0.361) searches "extension blocks on `x`'s type, base
// types, or implemented interfaces". The issue's repro is
//
//     public extension Object
//       public method Xyz(): int => 1;
//     end;
//     ...
//     var v := Console.In.Xyz();
//
// — an `extension Object` block, whose head is a BASE type of the receiver's
// `TextReader`, over the SYNTACTIC console receiver.
//
// MEASURED on the base (r30-c1 @ b7daad67c, `bezelc`): the program COMPILED,
// printed NOTHING and exited 0 — the only diagnostics were the two `internal:`
// degrade notes (#2434 / #3079), and NO "no member" refusal was drawn. The
// member was ADMITTED and then DROPPED: a silent wrong answer.
//
// WHY IT WAS ADMITTED. `ExprTC::anyExtensionAppliesToBuiltin` — the predicate
// the console-stream check asks "does an extension block declare this name
// for this receiver?" — answered TRUE for an `Object`-headed block for EVERY
// receiver, before the §26.5 matcher (`extensionFindMatchingAncestor`) was
// consulted. The matcher is the authority on applicability, and it does NOT
// reach `Object` for a built-in I/O-class receiver: a `TextReader` /
// `TextWriter` value is the i32 standard-stream DESCRIPTOR (stdlib §2.1 /
// §7.4; codegen's `lowerTypeRef`), not a heap object reference, so the
// callee's `this: Object` (an object pointer, §8.1) cannot carry it — the
// same reason the dictionary / set / linked-list families and the collection
// interface heads are outside the `Object` reachability table (#7822: "their
// `Object` view reads freed or foreign memory"). MEASURED: an `extension
// Object` member over a `Dictionary` / `IEnumerable` receiver is REFUSED with
// the ordinary no-member diagnostic, while the same block over an `Array<int>`
// / `StringBuilder` receiver DISPATCHES.
//
// So the predicate over-approximated in one direction only: it stood the "no
// member" refusal down for a block that is NOT a candidate, and the access
// then reached codegen with no dispatch to perform.
//
// THE REPAIR. The predicate asks the §26.5 matcher, and the console-stream
// check hands it the receiver's DECLARED type (stdlib §2.1) for the
// SYNTACTIC receiver — the property read itself stays UNTYPED (stdlib §2.1's
// rule, #7924's invariant), so no other path changes.
//
// THE VERDICT. The name is now a COMPILE ERROR AT THE NAME — §26.5 rule 2's
// own remedy: "Where neither rule 1 nor this search supplies the name,
// nothing supplies it: the access names no member and is a compile error at
// the name, the diagnostic naming the receiver's static type" — and the
// SYNTACTIC and the TYPED spellings of the SAME access draw the SAME
// diagnostic (the typed spelling used to be refused by codegen's #2457
// instead, which names the built-in type but not the member surface).
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile` +
// clang link + native exec). Every refusal row asserts the program's REFUSAL
// and the EXACT diagnostic, so every one is a POSITIVE observable: nothing
// here asserts the absence of a diagnostic.
//
// EVERY REFUSAL ROW IS RED ON THE BASE. On r30-c1 the syntactic spelling
// COMPILED and RAN (exit 0, nothing printed) and the typed spelling was
// refused by codegen's #2457 ("`Xyz` on built-in type `TextReader` produced
// no value, and no dispatch arm emitted any code for this call") — a
// different diagnostic. MEASURED, per row, with `--no-results-cache`.
//
// Spec: §26.5 rule 2 (the extension search and its no-member remedy),
// §26.2 (what can be extended), §2 / §12 ("every type derives from Object";
// "the implicit base is Object"), §8.1 (`Object`'s universal surface),
// §11.3 / §12.1 (the no-member diagnostic), stdlib §2.1 (the `Console` stream
// properties), stdlib §7.1 / §7.4 (the built-in I/O classes).
// Spec revision v0.361.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's block: a USER `extension Object` — a head that is a BASE type of
// the console stream's own type (§2, §12).
const char* kExtObject =
    "module M;\n"
    "import System.IO;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main()\n";

// THE ISSUE'S LITERAL REPRO — the SYNTACTIC console receiver.
const char* kIssueRepro =
    "    var v := Console.In.Xyz();\n"
    "    Console.WriteLine(v.ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The TYPED-LOCAL spelling of the SAME access — the same member on the same
// receiver TYPE, bound to a local. §26.5 rule 2: "The outcome is the same
// for every member access on a value, not only a call", and the two spellings
// of one receiver denote the same type, so they may not disagree.
const char* kTypedLocalRepro =
    "    var r: TextReader := Console.In;\n"
    "    var v := r.Xyz();\n"
    "    Console.WriteLine(v.ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The `TextWriter` twin — stdlib §2.1's `Out` / `Error` are `TextWriter`s, the
// other console-stream class of stdlib §7.4.
const char* kTextWriterSyntactic =
    "    var v := Console.Out.Xyz();\n"
    "    Console.WriteLine(v.ToString());\n"
    "  end Main;\n"
    "end Program;\n";

const char* kTextWriterTyped =
    "    var w: TextWriter := Console.Out;\n"
    "    var v := w.Xyz();\n"
    "    Console.WriteLine(v.ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The `Stream` twin — stdlib §7.1's byte-stream class. NOT a gtest row, and
// NOT part of this lane's change: a `Stream` value IS a heap object reference
// (stdlib §7.1; codegen's `lowerTypeRef` answers `ptr` for it), so unlike the
// two console-stream descriptor classes it HAS an `Object` view — the
// compiler's `Object`-reachability table does not admit it yet, which is a
// SEPARATE gap (filed by this lane). A row here would pin a verdict the
// follow-up must change.
//
// (The `Stream` receiver is not in the console-stream check's syntactic scope
// anyway: stdlib §2.1 declares `Console.In` a `TextReader` and `Console.Out` /
// `Console.Error` `TextWriter`s, so a `Stream` reaches the check only as a
// TYPED value — and there the predicate keeps its over-approximation, so the
// verdict stays codegen's own.)

// The refusal every row below asserts: the driver rejected the program at
// compile time (a real source location, not a crash / timeout / signal), and
// the diagnostic is the SPECIFIC no-member one — an ERROR, not the base's
// `internal:` degrade WARNING and not codegen's #2457 "produced no value"
// refusal.
bool rejectedWith(const std::string& program,
                  std::initializer_list<const char*> needles) {
    auto r = runAot(program);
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

// The ordinary no-member diagnostic, with the receiver's static type — the
// stdlib-DECLARED one (stdlib §2.1: `In: TextReader`, `Out`/`Error:
// TextWriter`; stdlib §7.1: `Stream`).
std::string noMember(const std::string& typeName) {
    return "no member `Xyz` on type `" + typeName + "` (§11.3, §12.1)";
}

// The POSITIVE CONTROL — the same `extension Object` block over a receiver
// that DOES have an `Object` view the compiler can dispatch through (an
// `Array<int>`, a heap collection per §4.4). It must still be ADMITTED and
// DISPATCHED: the fix narrows the `Object` head's APPLICABILITY, it does not
// stop the `Object` head from applying.
//
// It is green on BOTH arms, so it is not a plain gtest row (lane contract §7);
// it is the ONE permitted BOUNDARY CONTROL of this suite — the leak check a
// corpus case cannot express (§7) — and it is RED under a plausible wrong
// fix: one that refuses EVERY `Object`-headed extension over a built-in
// receiver (the `Array<int>` control would then be refused too). The commit
// body names that wrong fix.
const char* kArrayControlLoop =
    "module M;\n"
    "import System;\n"
    "public extension Object\n"
    "  public method Xyz(): int => 1;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      var xs: Array<int> := [1, 2, 3];\n"
    "      total := total + xs.Xyz();\n"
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

// ---- the issue's own repro ----------------------------------------------------

// The ISSUE'S LITERAL REPRO: an `extension Object` block (a BASE type of the
// receiver's `TextReader`) called on the SYNTACTIC console receiver. On the
// base this COMPILED, printed NOTHING and exited 0 — the member was admitted
// and dropped, with no diagnostic of any severity.
BEZEL_TEST(console_extension_base_type_9244,
           issue_repro_is_refused_at_the_name_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(std::string(kExtObject) + kIssueRepro,
                                   {noMember("TextReader").c_str()}));
}

// The TYPED-LOCAL spelling of the SAME access — the same member on the same
// receiver type — must draw the SAME diagnostic. On the base it was refused
// by codegen's #2457 instead ("`Xyz` on built-in type `TextReader` produced no
// value, and no dispatch arm emitted any code for this call"), which names
// the built-in type but not the member surface.
BEZEL_TEST(console_extension_base_type_9244,
           the_typed_local_spelling_draws_the_same_diagnostic_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(std::string(kExtObject) + kTypedLocalRepro,
                                   {noMember("TextReader").c_str()}));
}

// stdlib §2.1 / §7.4: the `TextWriter` twin — the SYNTACTIC `Console.Out`
// receiver, the other console-stream class.
BEZEL_TEST(console_extension_base_type_9244,
           the_textwriter_syntactic_spelling_is_refused_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(std::string(kExtObject) + kTextWriterSyntactic,
                                   {noMember("TextWriter").c_str()}));
}

// The `TextWriter` TYPED-LOCAL twin — the same agreement as the `TextReader`
// pair.
BEZEL_TEST(console_extension_base_type_9244,
           the_textwriter_typed_local_draws_the_same_diagnostic_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(std::string(kExtObject) + kTextWriterTyped,
                                   {noMember("TextWriter").c_str()}));
}

// ---- the boundary control -----------------------------------------------------

// The `Object` head still REACHES a receiver that has an `Object` view the
// compiler can dispatch through: 200 iterations of the `Array<int>` receiver,
// so a per-call leak cannot hide under the sanitizer's noise. The stdout and
// the exit code are asserted (the control's whole point: the fix narrows
// APPLICABILITY, it does not stop the `Object` head from applying).
BEZEL_TEST(console_extension_base_type_9244,
           the_object_head_still_reaches_an_array_receiver_over_200_iterations) {
    const JitResult r = runAot(kArrayControlLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// The same control under the ASan leg: the generated code is instrumented and
// run under AddressSanitizer / LeakSanitizer.
BEZEL_TEST(console_extension_base_type_9244,
           the_array_control_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kArrayControlLoop);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
