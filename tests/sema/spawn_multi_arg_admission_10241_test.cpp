// fix #10241 (stdlib §6.8 / spec §30.14, v0.361): a MULTI-ARGUMENT
// `Domain.Spawn(entry, a, b)` was ADMITTED and RAN, although every Spawn row
// stdlib §6.8 declares takes AT MOST ONE `arg`.
//
// THE GOVERNING TEXT.
//
//   stdlib §6.8 (v0.361), Bezel_Standard_Library.md:4574-4595 — the Spawn
//   rows, none of which binds more than ONE `arg`:
//       "public static method Spawn(entry: () -> ()): owned Task;
//        public static method Spawn<A>(entry: (owned A) -> (), owned arg: A):
//            owned Task where A: sendable, class;
//        public static method Spawn<A>(entry: (A) -> (), arg: A): owned Task
//            where A: sendable, notnull;"
//   — plus the six result-bearing rows and their async twins, each with the
//   same ONE `arg`. stdlib §6.8 (Bezel_Standard_Library.md:4607) states the
//   remedy in its own words: "For more than one argument, pass a sendable
//   class aggregating them, an `OwningArray<T>` of sendable elements, or a
//   `ChannelSender<T>` (§6.9) and send the rest." Its §6.8 example
//   (Bezel_Standard_Library.md:4707) aggregates the values into a
//   `WorkerCtx` for the same reason.
//
//   spec §30.14 (v0.361), Bezel_Language_Spec.md:10126 — "The compiler
//   enforces at the call site: ... Data enters the new domain only through
//   the explicit `arg` parameters, which must be of sendable types".
//
// THE DEFECT.
//
//   `Domain.Spawn` is a BUILT-IN static surface: stdlib §6.8 declares its
//   rows there and the `Domain` surface carries no `TypeSymbol`, so no
//   DECLARED formal type ever reached the call site. #10205 fixed the
//   entry LAMBDA's arity and #10210 the entry METHOD REFERENCE's arity —
//   both require the entry's arity to EQUAL the number of spawn arguments —
//   but neither bounded the number of spawn arguments itself. A call with
//   TWO spawn arguments therefore bound NO row and was admitted: the runtime
//   packs the spawn arguments into an array (src/codegen/LlvmBackend_Calls3.cpp
//   — "N>=2 params: arg is a malloc'd void*[N] array") and the spawned
//   domain's adapter unpacks one per entry parameter, so TWO values crossed
//   the domain boundary through a call that no row declares.
//
//   MEASURED on the base (r30-c1 @ 10c393227, `bezelc -o` then the linked
//   program), the issue's own repro:
//
//       module M;
//       import System;
//       public class Worker
//         public static method Make(a: int, b: int): int
//           return a + b;
//         end Make;
//       end Worker;
//       public class C
//         public static async method Main(): Task<int>
//           using var t := Domain.Spawn(Worker.Make, 1, 2);
//           var z := await t;
//           Console.WriteLine(z);
//           return 0;
//         end Main;
//       end C;
//
//       $ bezelc -o m.elf m.bzl      # compiles clean, exit 0, NO diagnostic
//       $ ./m.elf                   # 3
//
//   — two values crossed the domain boundary through a call that binds no row.
//
// THE FIX (src/sema/ExprTypecheck_Calls.cpp, the `Domain.Spawn` arm of
// `ExprTC::typeCall`).
//
//   The call must bind a DECLARED Spawn row, and every row takes the entry
//   plus AT MOST ONE `arg`: a call with two or more spawn arguments is
//   refused AT THE CALL SITE, with a located diagnostic naming stdlib §6.8
//   and its remedy.
//
// ORACLE.
//
//   `runAot` for the rejections (the diagnostic's TEXT at an EXACT
//   line:column — the first spawn argument that has no row to bind it) and
//   `runAotChecked` for the admitting control (200 iterations under the
//   ASan/LSan leg: a spawn argument the runtime failed to discharge would
//   show up as leaked allocations).
//
// ROWS.
//   R1 (RED on the base) — the issue's own repro, verbatim: a TWO-parameter
//      static method reference with TWO spawn arguments.
//   R2 (RED on the base) — the LAMBDA twin of R1: a TWO-parameter entry
//      lambda with TWO spawn arguments. #10205's arity rule does not cover
//      it (the arities MATCH), so this shape was admitted on the base too.
//   R3 (the admitting twin — the BOUNDARY CONTROL) — a ONE-parameter
//      static method reference with ONE spawn argument: stdlib §6.8's
//      `Spawn<A>(entry: (A) -> (), arg: A)` row, so it must still be
//      admitted, run, and print. This row is RED under the plausible wrong
//      fix "refuse every spawn that passes an argument" (the commit body
//      names it) and under "refuse every spawn at all"; it is base-green,
//      so it is a boundary control (one of the suite's two), not a pin.
//
// Authority: stdlib §6.8, spec §30.14 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// R1 — the issue's own repro, verbatim.
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "public class Worker\n"
    "  public static method Make(a: int, b: int): int\n"
    "    return a + b;\n"
    "  end Make;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(Worker.Make, 1, 2);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// R2 — the LAMBDA twin: a two-parameter entry lambda with two spawn
// arguments. #10205's arity rule matches here (2 == 2), so the shape bound
// no row and was admitted on the base.
const char* kLambdaTwoArgsRepro =
    "module M;\n"
    "import System;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(lambda(m: int, n: int) => m + n, 1, 2);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The call-site diagnostic, BY TEXT.
const char* kMultiArg =
    "Domain.Spawn takes at most one `arg`";

// The harness writes the program to a temporary file, so the PATH of a
// diagnostic differs per run; the LINE:COL are the program's own and are
// pinned here — the offending spawn argument, not the call.
bool diagnosticAt(const JitResult& r, const char* needle, int line, int col) {
    const std::string want = ":" + std::to_string(line) + ":" +
                             std::to_string(col) + ": " + needle;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(want) != std::string::npos) return true;
    return false;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// R1 — the issue's own repro. RED on the base: the program COMPILES and
// prints `3` — two values crossed the domain boundary through a call that
// binds no stdlib §6.8 row.
BEZEL_TEST(spawn_multi_arg_admission_10241,
           two_spawn_arguments_bind_no_row_rejected_spec_stdlib_6_8) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kMultiArg), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kMultiArg, 10, 49));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R2 — the LAMBDA twin. RED on the base: the arity rule of #10205 does not
// reach it (the entry's arity EQUALS the number of spawn arguments), so the
// call was admitted and ran.
BEZEL_TEST(spawn_multi_arg_admission_10241,
           two_spawn_arguments_over_a_lambda_entry_rejected_spec_stdlib_6_8) {
    auto r = runAot(kLambdaTwoArgsRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kMultiArg), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kMultiArg, 5, 69));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R3 — the ADMITTING twin, the boundary control: stdlib §6.8's
// `Spawn<A>(entry: (A) -> (), arg: A)` row binds a ONE-parameter entry with
// ONE spawn argument, so this program must still compile, run, and print.
// The loop runs the spawn 200 times under the checked AOT path (ASan/LSan):
// a spawn argument the runtime failed to discharge would show up as leaked
// allocations. RED under the plausible wrong fix "refuse every spawn that
// passes an argument".
BEZEL_TEST(spawn_multi_arg_admission_10241,
           one_spawn_argument_still_admitted_spec_stdlib_6_8) {
    auto r = runAotChecked(R"bzl(module M;
import System;
public class Worker
  public static method Make(m: int): int
    return m + 1;
  end Make;
end Worker;
public class C
  public static async method Main(): Task<int>
    var total := 0;
    for var i in 0..<200 do
      using var t := Domain.Spawn(Worker.Make, i);
      var v := await t;
      total := total + v;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20100\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
