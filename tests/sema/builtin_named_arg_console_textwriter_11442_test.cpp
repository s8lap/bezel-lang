// fix #11442 (§22.5, stdlib §2.1 / §7.4, v0.377): a named argument that
// names NO parameter is REFUSED at the built-in console's stream members —
// the same §22.5 refusal the static built-in `Console.WriteLine` already
// draws.
//
// THE RULE. §22.5 (v0.377), verbatim: "Each supplied argument binds exactly
// one parameter and each parameter is bound by at most one supplied
// argument". stdlib §2.1 declares `Console.WriteLine(value: string)` and
// stdlib §7.4 declares `TextWriter.WriteLine(value: string)` /
// `WriteLine(value: Object)` — the SAME parameter name (`value`) in both
// declaration blocks, so there is no reading under which a named argument is
// admissible at one spelling and not at the other.
//
// THE DEFECT. The §22.5 named-argument binder (`ExprTC::checkBuiltinNamedArgs`)
// reaches a built-in call only where its ONE claim decision
// (`builtinCallHeadHonouringArgNames`) answers "the compiler honours the
// name here". The claim decision reads the RECEIVER's type — and sema leaves
// the built-in console's STATIC property reads (`Console.Out` /
// `Console.Error`) UNTYPED outside a call-argument position (#7924's
// invariant: "the chained `Console.Out.Write` paths are syntactic"). The
// receiver therefore had no type, the claim decision found no head, and the
// binder never reached the call: the named argument was SILENTLY BOUND
// POSITIONALLY.
//
// Two things were missing, and both are fixed here:
//
//   1. the DECLARED PARAMETER NAME — the table's `names` column for
//      `TextWriter.Write` / `TextWriter.WriteLine` was EMPTY although stdlib
//      §7.4 declares the parameter as `value` (`src/common/BuiltinRegistry.cpp`,
//      the ONE built-in parameter table), so `TextWriter` was the one head the
//      table declared a member for and named no parameter on;
//   2. the CLAIM — the receiver's DECLARED type is now read from the registry
//      row (`builtinPropertyRow`: "Sema leaves some static reads untyped
//      (#7924), and the row is then the only record of their type"), so the
//      binder reaches the call.
//
// MEASURED on the base (r49-batch49p @ 73022ecbf, build/bezelc, AOT): every
// program below COMPILED CLEAN, printed its argument and exited 0 — the
// unknown name was ignored and the argument bound to `value` positionally —
// while the static sibling `Console.WriteLine(nope := "s")` was correctly
// refused with the §22.5 binder's own sentence.
//
// The §7.5 null-conditional spelling (`Console.Out?.WriteLine(...)`) performs
// the SAME access as the `.` spelling, so it may not disagree about
// admissibility either: it is refused too.
//
// ORACLE. `runAotChecked` — the AOT path with the sanitizer net. The program
// is rejected at compile time, so the sanitizer leg never runs; the oracle
// that CARRIES the rejection is the checked one.
//
// The valid twins (`Console.Out.WriteLine(value := "s")` and the positional
// spellings) are green on the base and are therefore NOT gtest rows: they
// live in the producer's corpus candidates (`corpus-candidates/`).

#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The §22.5 binder's own sentence for an unknown name — the wording the
// static sibling `Console.WriteLine` already draws.
constexpr char kUnknownName[] = "has no parameter named";

// The §22.5 rule the refusal cites.
constexpr char kRule[] = "\xC2\xA7""22.5";

// `body` is Main's statement list.
std::string program(const std::string& body) {
    return "module M;\n"
           "import System;\n"
           "public class Program\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The refusal: exactly one error, carrying the §22.5 binder's sentence.
void expectUnknownNameRefused(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kUnknownName));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRule));
}

}  // namespace

// THE ISSUE'S REPRO — the instance spelling of the static sibling's mistake.
BEZEL_TEST(builtin_named_arg_console_textwriter_11442,
           console_out_writeline_unknown_name_is_refused) {
    expectUnknownNameRefused(runAotChecked(
        program("    Console.Out.WriteLine(nope := \"s\");\n")));
}

// The SAME member reached through the other stream property — stdlib §2.1
// declares `Error` with the same `TextWriter` type, so the two spellings may
// not disagree about admissibility either.
BEZEL_TEST(builtin_named_arg_console_textwriter_11442,
           console_error_writeline_unknown_name_is_refused) {
    expectUnknownNameRefused(runAotChecked(
        program("    Console.Error.WriteLine(nope := \"s\");\n")));
}

// The sibling MEMBER of the same head — stdlib §7.4 declares
// `Write(value: string)` / `Write(value: Object)` with the same parameter
// name, so the same refusal is drawn.
BEZEL_TEST(builtin_named_arg_console_textwriter_11442,
           console_out_write_unknown_name_is_refused) {
    expectUnknownNameRefused(runAotChecked(
        program("    Console.Out.Write(nope := \"s\");\n")));
}

// §7.5: the `?.` spelling performs the SAME access as the `.` spelling, so
// the two spellings of ONE member may not disagree about whether the call is
// ADMITTED.
BEZEL_TEST(builtin_named_arg_console_textwriter_11442,
           console_out_null_conditional_unknown_name_is_refused) {
    expectUnknownNameRefused(runAotChecked(
        program("    Console.Out?.WriteLine(nope := \"s\");\n")));
}

// The `TextWriter`-TYPED receiver — the same member reached through a
// variable of the declared type rather than through the property read.
BEZEL_TEST(builtin_named_arg_console_textwriter_11442,
           a_text_writer_typed_receiver_with_an_unknown_name_is_refused) {
    expectUnknownNameRefused(runAotChecked(
        program("    var w: TextWriter := Console.Out;\n"
                "    w.WriteLine(nope := \"s\");\n")));
}

// The `TextReader` receiver: stdlib §7.4 declares `Read(): int`,
// `ReadLine(): string?` and `ReadToEnd(): string` — no parameter at all — so
// a named argument names NO parameter (§22.5) and the call is refused.
BEZEL_TEST(builtin_named_arg_console_textwriter_11442,
           console_in_readtonend_with_an_unknown_name_is_refused) {
    expectUnknownNameRefused(runAotChecked(
        program("    Console.In.ReadToEnd(nope := \"x\");\n")));
}
