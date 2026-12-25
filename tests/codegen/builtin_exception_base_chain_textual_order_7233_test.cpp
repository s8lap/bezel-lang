// Spec-derived regression test for the EVALUATION ORDER of a built-in
// exception's construction arguments — at the `base(...)` chain site and at the
// §22.10 inheritance-clause site.
//
// spec §22.5 "Optional parameters and named arguments" — *Evaluation order*
// (v0.377);
// spec §22.10 "Inheritance and base calls" (v0.377);
// spec §12.8 "Constructor chaining" (v0.377);
// spec §31.4 "Standard exception types" (v0.377).
//
// THE SENTENCE THAT DECIDES. §22.5 (v0.377): "A call's supplied argument
// expressions are evaluated in call-site textual order — left to right as
// written, for positional and named arguments alike; naming an argument
// changes which parameter it binds to, never when it runs … The order is
// observable through side-effecting arguments and non-constant defaults … and
// is normative." §22.5 says where the rule reaches: every construction site in
// the language reaches it through the same binding — a call, a `new`
// expression, and a record construction alike.
//
// THE DEFECT. The `base(...)` chain call into a BUILT-IN exception read its two
// slots in PARAMETER order — the `message` slot first, the second slot second —
// and lowered the argument expression of each slot where it read it. So a
// REORDERED named chain ran its arguments in the order the PARAMETERS are
// declared, not the order they are WRITTEN:
//
//   base(cause := s.NewCause(), message := s.Msg)
//
// ran `s.Msg` first and `s.NewCause()` second, where §22.5 requires the
// written order (`s.NewCause()` first). The `new` site of the SAME constructor
// printed the written order — the two construction sites of one constructor
// disagreed about WHEN an argument runs.
//
// MEASURED on the base of this fix (r49-m72-7233-r2 @ ac9ad0e16, `build/
// bezelc`, AOT): the trace the program below prints was `13` (the message ran
// first) where §22.5 requires `31`; the `new` site of the same constructor
// printed `31`.
//
// The §22.10 INHERITANCE-CLAUSE site — `class MyEx(s: Src): Exception(cause :=
// s.NewCause(), message := s.Msg)` — is the THIRD construction site of the
// same constructor, and it was worse: it bound its arguments POSITIONALLY, so
// the CAUSE was stored in the MESSAGE slot and the program died with a
// SIGSEGV. MEASURED on the same base: rc=139 after printing `31`.
//
// THE FIX. One textual-order pre-pass (`Emitter::pinCtorArgsInTextualOrder`)
// now runs at all three sites: it lowers every supplied argument ONCE, in
// TEXTUAL order, and pins each result, so the site's own arm reads the pins
// and stores each value in the slot §22.5 BINDS it to. The `new` site already
// had that shape (#3423); the chain site and the clause site now share it.
//
// ORACLE. `runAot` — the AOT oracle (a forked `Driver::compileFile` + clang
// link + native execution). Each row asserts the program's own stdout AND
// that the program RAN (a SIGSEGV is a failed run, not a stdout mismatch), so
// the clause twin's crash on the base cannot pass.
//
// ROWS.
//   Row 1 — the CHAIN site: a reordered named chain runs its arguments in the
//           order they are WRITTEN. RED on the base (the trace was `13`).
//   Row 2 — the CLAUSE twin (§22.10): the same shape spelled as an
//           inheritance clause. RED on the base (the program died with a
//           SIGSEGV: the cause was stored in the message slot).
//
// The admitting twins (the positional chain, the named chain in declaration
// order, the `new` site of the same constructor) are green on the base, so
// they pin nothing here; they are corpus cases, in the harvest lane's
// `corpus-candidates/` directory, each with the spec sentence that decides
// its verdict.

#include <cstdio>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The `Src` helper: a trace digit per argument expression, so the ORDER the
// arguments ran in is observable in the program's own output. `1` = the
// message argument ran, `3` = the cause argument ran.
std::string srcClass() {
    return "public class Src\n"
           "  public Trace: int := 0;\n"
           "  public owned TheCause: Exception := new Exception(\"c\");\n"
           "  public property Msg: string => NoteM();\n"
           "  public method NoteM(): string\n"
           "    Trace := Trace * 10 + 1;\n"
           "    return \"m\";\n"
           "  end NoteM;\n"
           "  public method NewCause(): Exception\n"
           "    Trace := Trace * 10 + 3;\n"
           "    return TheCause;\n"
           "  end NewCause;\n"
           "end Src;\n";
}

// The program: the trace and the message, one line each. `runAot`'s
// `stdoutText` keeps the line endings, so the expectation is spelled out.
constexpr const char* kTraceOnly = "31\n";

void dumpDiagnostics(const JitResult& r) {
    std::fprintf(stderr, "  diagnostics (count=%zu):\n",
                 r.diagnostics.diagnostics().size());
    for (const auto& d : r.diagnostics.diagnostics())
        std::fprintf(stderr, "    [%s]\n", d.message.c_str());
}

}  // namespace

// ── §22.5: the chain site evaluates its arguments in TEXTUAL order ─────────
//
// FAIL-WITHOUT: on the base (r49-m72-7233-r2 @ ac9ad0e16) this printed `13` —
// the MESSAGE parameter's argument ran first, because the chain site read its
// slots in parameter order.
BEZEL_TEST(codegen_builtin_exception_base_chain_textual_order_7233,
           chain_reordered_named_arguments_evaluate_in_textual_order_spec_22_5) {
    const std::string source =
        "module M;\n" +
        srcClass() +
        "public class MyEx: Exception\n"
        "  public constructor(s: Src) base(cause := s.NewCause(), message := s.Msg); end constructor;\n"
        "end MyEx;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var src := new Src();\n"
        "    var ex := new MyEx(src);\n"
        "    Console.WriteLine(src.Trace.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAot(source);
    if (!r.ran) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, kTraceOnly);
}

// ── §22.10: the inheritance-clause twin ───────────────────────────────────
//
// FAIL-WITHOUT: on the base this printed `31` and then died with a SIGSEGV —
// the clause site bound its arguments POSITIONALLY, so the CAUSE was stored in
// the MESSAGE slot.
BEZEL_TEST(codegen_builtin_exception_base_chain_textual_order_7233,
           clause_reordered_named_arguments_evaluate_in_textual_order_spec_22_10) {
    const std::string source =
        "module M;\n" +
        srcClass() +
        "public class MyEx(s: Src): Exception(cause := s.NewCause(), message := s.Msg) end MyEx;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var src := new Src();\n"
        "    var ex := new MyEx(src);\n"
        "    Console.WriteLine(src.Trace.ToString());\n"
        "    Console.WriteLine(ex.Message);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAot(source);
    if (!r.ran) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The trace (`31` — the cause ran first, the written order) and the
    // message (`m` — the message slot holds the MESSAGE argument, not the
    // cause).
    BEZEL_EXPECT_EQ(r.stdoutText, "31\nm\n");
}

// ── §37.6: a fresh cause that a GENERIC factory returns ────────────────────
//
// Lowering the argument emits the factory's instantiation, whose own scope
// reallocates the stack of disposal lists. A list that was looked up before the
// argument crashed the compiler here. Base: the fresh cause leaks.
BEZEL_TEST(codegen_builtin_exception_base_chain_textual_order_7233,
           fresh_cause_of_a_generic_factory_is_released_spec_37_6) {
    JitResult r = bezel::test::runAotChecked(R"BZL(
module M;
public class Maker
  public static method Make<T>(v: T): owned Exception
    return new Exception("generic");
  end Make;
end Maker;
public class Chain: Exception
  public constructor(m: string) base(m, Maker.Make(1)); end constructor;
end Chain;
public class Named: Exception
  public constructor(m: string) base(cause := Maker.Make(1L), message := m); end constructor;
end Named;
public class Clause(m: string): Exception(m, Maker.Make('c')) end Clause;
public class C
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      using var a := new Chain("one");
      using var b := new Named("two");
      using var c := new Clause("three");
      n := n + a.Message.Length + b.Message.Length + c.Message.Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end C;
)BZL");
    if (!r.ran) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2200\n");
}
