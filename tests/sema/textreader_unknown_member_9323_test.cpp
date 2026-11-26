// Regression tests for issue #9323 — an UNKNOWN member called on a
// `TextReader` inside a `Console.WriteLine` argument COMPILED with only the
// `internal:` #2434 / #3079 degrade notes, DROPPED the whole statement and
// exited 0.
//
// THE DEFECT. stdlib §7.4 (v0.359) declares, on the abstract `TextReader`:
//
//     public abstract method Read(): int;        // next char as int, or -1 at EOF
//     public abstract method ReadLine(): string?; // null at EOF
//     public method ReadToEnd(): string;
//     destructor;                                  // releases the underlying resource
// end TextReader;
//
// — FOUR rows, and `Nonexistent` is on NONE of them. stdlib §2.1 (v0.359)
// declares `Console.In` as that class's ONE instance ("`TextReader` has no
// concrete subclass in this library: its one instance is `Console.In`"), and
// §26.5 rule 2 (v0.359) says of a name that neither rule 1 nor the extension
// search supplies: "nothing supplies it: the access names no member and is a
// compile error at the name, the diagnostic naming the receiver's static
// type."
//
// THE HOLE. The built-in `TextReader` has NO user declaration, so the
// ordinary member lookup finds NO instance member on a value of its type: the
// access was left UNTYPED and UNREPORTED, and the verdict came from CODEGEN,
// which rejects only the positions that reach its own dispatch. MEASURED on
// the base r30-c1 (1879b994e), `bezelc -c`:
//
//     var t: TextReader := Console.In;
//     Console.WriteLine(t.Bogus());            -> exit 1, codegen's #2457 reject
//     var v := t.Bogus();                      -> exit 1, codegen's #2457 reject
//     t.Bogus();                               -> exit 1, codegen's #2457 reject
//     Console.WriteLine(t.Bogus().ToString()); -> exit 0, TWO `internal:`
//                                                  warnings, and the statement
//                                                  is DROPPED
//     var v := t.Bogus().ToString();           -> exit 0, ONE `internal:`
//                                                  warning
//     var v := t?.Bogus();                     -> exit 0, ONE `internal:`
//                                                  warning
//
// — the SAME unknown member, one hop further out, COMPILES. The program
// exits 0 and prints nothing where the spec requires a compile error.
//
// THE FIX. `ExprTC::checkConsoleStreamMemberAccess` (src/sema/
// ExprTypecheck_Exprs.cpp) now recognises the TYPED receiver — a VALUE of one
// of the three compiler-known built-in I/O classes — beside the SYNTACTIC
// `Console.In` / `Console.Out` / `Console.Error` property read it already
// knew (#9184). The two spellings denote the SAME type, so they may not
// disagree about whether a member exists, and the refusal is the ORDINARY
// no-member diagnostic:
//
//     no member `Nonexistent` on type `TextReader` (§11.3, §12.1)
//
// ORACLE. `runAot` — the real AOT path (fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row asserts the program's REFUSAL and the
// EXACT diagnostic, so every row is a POSITIVE observable: nothing here
// asserts the absence of a diagnostic.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 all five programs COMPILED and RAN
// (exit 0) — the `internal:` degrade notes are warnings, not errors — so
// `r.ran` was TRUE and there was no diagnostic to match. MEASURED, per row,
// with `--no-results-cache`; see the commit body.
//
// Spec: stdlib §7.4 (the `TextReader` / `TextWriter` declarations), stdlib
// §7.1 (the `Stream` declaration), stdlib §2.1 (`Console.In` / `Console.Out` /
// `Console.Error`), language spec §26.5 rule 2 (a name neither rule 1 nor the
// extension search supplies is a compile error at the name), §11.3 / §12.1
// (the no-member diagnostic), §7.5 / §7.8 (the `?.` and postfix-`!` receiver
// spellings). Spec revision v0.359.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The ISSUE'S LITERAL REPRO (r43-rev-c60-9247's `probes/t3/C.bzl`):
// `Console.WriteLine(t.Nonexistent().ToString());` — the unknown member
// inside a `Console.WriteLine` ARGUMENT.
const char* kIssueRepro =
    "module P;\n"
    "import System;\n"
    "import System.IO;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t: TextReader := Console.In;\n"
    "    Console.WriteLine(t.Nonexistent().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE SAME ACCESS OUTSIDE `Console.WriteLine` — a local initializer. §26.5
// rule 2 is about the ACCESS, not about the position the access sits in.
const char* kInitializerPosition =
    "module P;\n"
    "import System;\n"
    "import System.IO;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t: TextReader := Console.In;\n"
    "    var v := t.Nonexistent().ToString();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `TextWriter` twin — stdlib §7.4's other console-stream class, the type
// of `Console.Out` / `Console.Error`.
const char* kTextWriterRepro =
    "module P;\n"
    "import System;\n"
    "import System.IO;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var w: TextWriter := Console.Out;\n"
    "    Console.WriteLine(w.Nonexistent().ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `Stream` twin — stdlib §7.1's byte-stream class. The receiver is a
// PARAMETER, so the program has no file-system side effect when it runs.
const char* kStreamRepro =
    "module P;\n"
    "import System;\n"
    "import System.IO;\n"
    "public class Program\n"
    "  public static method F(s: Stream): int\n"
    "    Console.WriteLine(s.Nonexistent().ToString());\n"
    "    return 0;\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The NULL-CONDITIONAL spelling — §7.5: "`x?.M` returns null if `x` is null;
// otherwise it performs the access", so `t?.Nonexistent()` is the SAME access
// `t.Nonexistent()` is, and the two may not disagree (§26.5 rule 2).
const char* kNullConditionalSpelling =
    "module P;\n"
    "import System;\n"
    "import System.IO;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t: TextReader := Console.In;\n"
    "    var v := t?.Nonexistent();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The rejection every row below asserts: the driver rejected the program at
// compile time (a real source location, not a crash / timeout / signal), and
// the diagnostic is the SPECIFIC no-member one — and it is an ERROR, not the
// base's `internal:` degrade WARNING.
bool rejectedWith(const char* program,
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
// stdlib-DECLARED one. The same wording the SYNTACTIC spelling draws
// (#9184), so the two spellings of ONE access agree.
std::string noMember(const std::string& typeName) {
    return "no member `Nonexistent` on type `" + typeName + "` (§11.3, §12.1)";
}

}  // namespace

// stdlib §7.4 + §26.5 rule 2: the ISSUE'S OWN PROGRAM — `Nonexistent` is on
// none of §7.4's four `TextReader` rows, so the access is a compile error at
// the name.
BEZEL_TEST(textreader_unknown_member_9323,
           unknown_member_on_a_textreader_local_in_a_call_argument_is_refused_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(kIssueRepro, {noMember("TextReader").c_str()}));
}

// §26.5 rule 2: "The outcome is the same for every member access on a value,
// not only a call" — the POSITION of the access is not the question, so the
// same access in a local initializer is the same refusal.
BEZEL_TEST(textreader_unknown_member_9323,
           unknown_member_on_a_textreader_local_in_an_initializer_is_refused_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(kInitializerPosition,
                                   {noMember("TextReader").c_str()}));
}

// stdlib §7.4 + §26.5 rule 2: the `TextWriter` twin — the other console-stream
// class, and the type of `Console.Out` / `Console.Error`.
BEZEL_TEST(textreader_unknown_member_9323,
           unknown_member_on_a_textwriter_local_in_a_call_argument_is_refused_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(kTextWriterRepro,
                                   {noMember("TextWriter").c_str()}));
}

// stdlib §7.1 + §26.5 rule 2: the `Stream` twin — the third compiler-known
// built-in I/O class, and the one stdlib §1 *Extensibility* opens beside §7.4's
// two.
BEZEL_TEST(textreader_unknown_member_9323,
           unknown_member_on_a_stream_parameter_in_a_call_argument_is_refused_7_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(kStreamRepro, {noMember("Stream").c_str()}));
}

// §7.5 + §26.5 rule 2: the NULL-CONDITIONAL spelling performs the SAME access
// the `.` spelling does, so the two may not disagree about whether the member
// exists.
BEZEL_TEST(textreader_unknown_member_9323,
           unknown_member_on_a_textreader_local_through_the_null_conditional_spelling_is_refused_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(kNullConditionalSpelling,
                                   {noMember("TextReader").c_str()}));
}
