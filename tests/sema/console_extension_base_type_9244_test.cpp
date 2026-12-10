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
// `TextWriter` value is the i32 standard-stream DESCRIPTOR (stdlib §7.4 /
// §2.1; codegen's `lowerTypeRef`), not a heap object reference, so the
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
// THE FIRST REPAIR (this lane's #9244 commit, `a38a0c823`). The predicate
// asks the §26.5 matcher, and the console-stream check hands it the receiver's
// DECLARED type (stdlib §2.1) for the SYNTACTIC receiver — the property read
// itself stays UNTYPED (stdlib §2.1's rule, #7924's invariant), so no other
// path changes.
//
// THE VERDICT THEN WAS: the name became a COMPILE ERROR AT THE NAME — §26.5
// rule 2's own remedy: "Where neither rule 1 nor this search supplies the
// name, nothing supplies it: the access names no member and is a compile error
// at the name, the diagnostic naming the receiver's static type" — and the
// SYNTACTIC and the TYPED spellings of the SAME access drew the SAME
// diagnostic.
//
// fix #10521 (§26.5 rule 2, §2, §12, §8.1, §8.5, stdlib §2.1 / §7.4,
// v0.361) WITHDRAWS that verdict, and this file's rows move with it. The
// refusal was a STOPGAP, and the issue says so in as many words: "with it
// (bd3dc1b7f) the call is refused with 'no member `Xyz` on type `TextReader`'.
// That text is false per the spec; the refusal is a stopgap." §26.5 rule 2
// DOES supply the name for these receivers — `Object` is a BASE TYPE of a
// console-stream receiver (§2 / §12) — and the only thing that kept the
// compiler from dispatching it was that a console-stream VALUE is the i32
// standard-stream DESCRIPTOR, so the callee's `this: Object` had nothing to
// carry. fix #10521 gives each standard stream an OBJECT (the runtime-owned
// singleton that stream denotes), so the ordinary vtable dispatch IS the
// `Object` view and the member DISPATCHES.
//
// THE INVARIANT THIS FILE STILL PINS is #9244's own, and it is UNCHANGED: the
// access must never be ADMITTED-and-DROPPED. Before #9244 it was silently
// dropped; #9244 made it a refusal; fix #10521 makes it a DISPATCH. What
// changed is WHICH of the two honest outcomes #26.5 rule 2's own remedy
// admits — and the spec decides which: the search DOES supply the name.
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row below is a POSITIVE observable: a
// program that RUNS and prints the expected stdout.
//
// EVERY ROW IS RED ON THE BASE THAT fix #10521 REPLACES (r30-c1 @ 7015bada8):
// the programs are REFUSED at compile time ("no member `Xyz` on type
// `TextReader` (§11.3, §12.1)"), so they never ran and nothing was printed.
// MEASURED, per row, with `--no-results-cache`.
//
// Spec: §26.5 rule 2 (the extension search and its no-member remedy),
// §26.2 (what can be extended), §2 / §12 ("every type derives from Object";
// "the implicit base is Object"), §8.1 (`Object`'s universal surface),
// §8.5 (the class default `ToString` is the qualified name), §11.3 / §12.1
// (the no-member diagnostic), stdlib §2.1 (the `Console` stream properties),
// stdlib §7.1 / §7.4 (the built-in I/O classes). Spec revision v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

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

// The `Stream` twin — stdlib §7.1's byte-stream class. NOT a gtest row: a
// `Stream` value IS a heap object reference (stdlib §7.1; codegen's
// `lowerTypeRef` answers `ptr` for it), so unlike the two console-stream
// descriptor classes it HAS an `Object` view — and #10513 has since admitted
// it to the `Object`-reachability table, so it dispatches too. It is a
// DIFFERENT head with its own commit and its own rows; a row here would pin a
// verdict another lane owns.
//
// (The `Stream` receiver is not in the console-stream check's syntactic scope
// anyway: stdlib §2.1 declares `Console.In` a `TextReader` and `Console.Out` /
// `Console.Error` `TextWriter`s, so a `Stream` reaches the check only as a
// TYPED value — and there the predicate keeps its over-approximation, so the
// verdict stays codegen's own.)

// The POSITIVE CONTROL — the same `extension Object` block over a receiver
// that DOES have an `Object` view the compiler can dispatch through (an
// `Array<int>`, a heap collection per §4.4). It must still be ADMITTED and
// DISPATCHED: fix #10521 WIDENS the `Object` head's APPLICABILITY (it admits
// the console streams), it does not stop the `Object` head from applying.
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
// base that fix #10521 replaces this COMPILED, printed NOTHING and exited 0 —
// the member was admitted and dropped, with no diagnostic of any severity;
// the verdict #9244 installed in between was a REFUSAL at the name. fix
// #10521 makes it DISPATCH: the member is supplied and the value is printed.
BEZEL_TEST(console_extension_base_type_9244,
           issue_repro_dispatches_26_5) {
    const JitResult r = runAot(std::string(kExtObject) + kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The TYPED-LOCAL spelling of the SAME access — the same member on the same
// receiver type — must AGREE with the syntactic one: §26.5 rule 2's outcome
// "is the same for every member access on a value, not only a call", and the
// two spellings of one receiver denote the same type. (On the base the typed
// spelling was refused by codegen's #2457 — "`Xyz` on built-in type
// `TextReader` produced no value, and no dispatch arm emitted any code for
// this call" — a diagnostic that names the built-in type but not the member
// surface. Now both spellings dispatch and print the same value.)
BEZEL_TEST(console_extension_base_type_9244,
           the_typed_local_spelling_dispatches_the_same_value_26_5) {
    const JitResult r = runAot(std::string(kExtObject) + kTypedLocalRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// stdlib §2.1 / §7.4: the `TextWriter` twin — the SYNTACTIC `Console.Out`
// receiver, the other console-stream class.
BEZEL_TEST(console_extension_base_type_9244,
           the_textwriter_syntactic_spelling_dispatches_26_5) {
    const JitResult r = runAot(std::string(kExtObject) + kTextWriterSyntactic);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The `TextWriter` TYPED-LOCAL twin — the same agreement as the `TextReader`
// pair.
BEZEL_TEST(console_extension_base_type_9244,
           the_textwriter_typed_local_dispatches_the_same_value_26_5) {
    const JitResult r = runAot(std::string(kExtObject) + kTextWriterTyped);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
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
