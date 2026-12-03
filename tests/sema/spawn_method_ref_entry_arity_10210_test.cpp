// fix #10210 (stdlib §6.8 / spec §30.14, v0.361): a `Domain.Spawn` entry
// METHOD REFERENCE whose arity matches no Spawn row was ADMITTED, and the
// spawned domain called the entry method with a NULL argument (SIGSEGV).
//
// THE GOVERNING TEXT.
//
//   stdlib §6.8 (v0.361), Bezel_Standard_Library.md:4574-4578 — the Spawn
//   rows, each of which takes the entry's PARAMETERS as SEPARATE arguments:
//       "public static method Spawn(entry: () -> ()): owned Task;
//        public static method Spawn<A>(entry: (owned A) -> (), owned arg: A):
//            owned Task where A: sendable, class;
//        public static method Spawn<A>(entry: (A) -> (), arg: A): owned Task
//            where A: sendable, notnull;"
//   — a ZERO-parameter entry row takes no `arg`, a ONE-parameter entry row
//   takes a matching `arg`. No row binds a parameterised entry without its
//   `arg`.
//
//   spec §30.14 (v0.361), Bezel_Language_Spec.md:10126 — "The compiler
//   enforces at the call site: ... Data enters the new domain only through
//   the explicit `arg` parameters, which must be of sendable types".
//
// THE DEFECT.
//
//   `Domain.Spawn` is a BUILT-IN static surface: stdlib §6.8 declares its
//   `entry` parameter there, and the `Domain` surface carries no
//   `TypeSymbol`, so no DECLARED formal type ever reached the call site and
//   the entry's ARITY was never checked against the number of spawn
//   arguments (#10205 fixed the LAMBDA entry; the METHOD-REFERENCE entry was
//   left open and filed as this issue).
//
//   MEASURED on the base (r30-c1 @ ee9612b91, `bezelc -o` then the linked
//   program):
//
//       module M;
//       import System;
//       public sealed class Msg
//         public N: int;
//         public constructor()
//           N := 4;
//         end constructor;
//       end Msg;
//       public class Worker
//         public static method Make(m: Msg): int
//           return m.N;
//         end Make;
//       end Worker;
//       public class C
//         public static async method Main(): Task<int>
//           using var t := Domain.Spawn(Worker.Make);
//           var z := await t;
//           Console.WriteLine(z);
//           return 0;
//         end Main;
//       end C;
//
//       $ bezelc -o mref.elf mref.bzl     # compiles clean, exit 0, NO diagnostic
//       $ ./mref.elf                     # Segmentation fault (exit 139)
//
//   and under ASan:
//
//       AddressSanitizer: DEADLYSIGNAL
//       ==2124898==ERROR: AddressSanitizer: SEGV on unknown address
//           0x00000000000c
//           #0 ... in bz$M.Worker$Make
//           #1 ... in spawn.adapter$0 bezel
//           #2 ... in bz_domain_spawn::$_0::__invoke(void*, void*)
//               src/runtime/bezel_runtime_concurrency.cpp:4557:24
//           #3 ... in domain_drain(bz_domain_t*)
//               src/runtime/bezel_runtime_concurrency.cpp:637:13
//
//   — the front end ADMITS the call, the static-method ADAPTER calls the
//   entry method with the spawn's argument slot, which the sender never
//   filled, and the spawned domain dereferences the null.
//
//   The other arities are wrong in the same family, and were measured on the
//   base the same way: a ZERO-parameter entry with ONE spawn argument binds
//   no row either — the argument is silently dropped (the program prints the
//   entry's own result, `0`, and the spawned argument never reaches the
//   entry); a ONE-parameter entry with TWO spawn arguments binds no row
//   either — the sender packs the two arguments into an array and the
//   adapter reads the ARRAY as the parameter value, so the program prints
//   garbage (`463311056`).
//
// THE FIX (src/sema/ExprTypecheck_Calls.cpp, the #10137/#10174/#10205
// Domain.Spawn entry check in `ExprTC::typeCall`).
//
//   The entry method reference's arity must equal the number of spawn
//   arguments, exactly as #10205 requires of the entry LAMBDA: a method
//   reference whose arity matches no row is refused AT THE CALL SITE, with a
//   located diagnostic, before the adapter can call the entry with a null
//   argument.
//
// ORACLE.
//
//   `runAot` for all four rejections (the diagnostic's TEXT at an EXACT
//   line:column of the offending entry reference).
//
// ROWS.
//   R1 (RED on the base) — the issue's own repro, verbatim: a ONE-parameter
//      static method reference on a no-argument call. On the base the
//      program COMPILES and the spawned domain SEGFAULTS.
//   R2 (RED on the base) — a ZERO-parameter method reference on a
//      ONE-argument call.
//   R3 (RED on the base) — a ONE-parameter method reference on a
//      TWO-argument call.
//   R4 (RED on the base) — an INSTANCE-bound method reference (the receiver
//      is a borrow of the origin domain, so §30.14's capture-free rule
//      refuses it too; the arity rule is a second, independent requirement
//      of the same call — `Domain.Spawn(w.Make, 7)` would bind the
//      `Spawn<A>(entry: (A) -> (), arg: A)` row, `Domain.Spawn(w.Make)`
//      binds none).
//
//   The ADMITTING twins — a ZERO-parameter method reference with no `arg`,
//   a ONE-parameter method reference WITH its matching `arg`, an `owned R`
//   result, and the unqualified spelling — are base-green, so they are
//   CONFORMANCE CORPUS cases, not gtest rows (a base-green gtest row pins
//   nothing); see the lane's `probes/corpus-candidates/`.
//
// Authority: stdlib §6.8, spec §30.14 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// R1 — the issue's own repro, verbatim.
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "public sealed class Msg\n"
    "  public N: int;\n"
    "  public constructor()\n"
    "    N := 4;\n"
    "  end constructor;\n"
    "end Msg;\n"
    "public class Worker\n"
    "  public static method Make(m: Msg): int\n"
    "    return m.N;\n"
    "  end Make;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(Worker.Make);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// R2 — a ZERO-parameter entry with ONE spawn argument: stdlib §6.8 declares
// no row for it (the one-parameter rows take their `arg` with them).
const char* kZeroParamOneArgRepro =
    "module M;\n"
    "import System;\n"
    "public class Worker\n"
    "  public static method Zero(): int\n"
    "    return 0;\n"
    "  end Zero;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(Worker.Zero, 7);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// R3 — a ONE-parameter entry with TWO spawn arguments: no row binds two
// spawn arguments (every Spawn row takes at most one `arg`).
const char* kOneParamTwoArgsRepro =
    "module M;\n"
    "import System;\n"
    "public class Worker\n"
    "  public static method Make(m: int): int\n"
    "    return m;\n"
    "  end Make;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Domain.Spawn(Worker.Make, 7, 8);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// R4 — an INSTANCE-bound method reference: the receiver is a borrow of the
// origin domain (§30.14's capture-free rule refuses the entry), and the
// entry's arity binds no row either.
const char* kInstanceBoundRepro =
    "module M;\n"
    "import System;\n"
    "public class Worker\n"
    "  public method Make(m: int): int\n"
    "    return m;\n"
    "  end Make;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var w := new Worker();\n"
    "    using var t := Domain.Spawn(w.Make);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The call-site diagnostic, BY TEXT.
const char* kEntryArity =
    "Domain.Spawn entry method reference takes";

// The harness writes the program to a temporary file, so the PATH of a
// diagnostic differs per run; the LINE:COL are the program's own and are
// pinned here — the offending entry reference, not the call.
bool diagnosticAt(const JitResult& r, const char* needle, int line, int col) {
    const std::string want = ":" + std::to_string(line) + ":" +
                             std::to_string(col) + ": " + needle;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(want) != std::string::npos) return true;
    return false;
}

}  // namespace

// R1 — the issue's own repro. RED on the base: the program COMPILES, runs,
// and the spawned domain SEGFAULTS on the null argument — the front end
// never refuses the call.
BEZEL_TEST(spawn_method_ref_entry_arity_10210,
           spawn_static_method_ref_one_param_without_arg_rejected_spec_stdlib_6_8) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kEntryArity), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kEntryArity, 16, 33));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R2 — the zero-parameter entry with a spawn argument. RED on the base: the
// call is admitted and the spawn argument is silently dropped.
BEZEL_TEST(spawn_method_ref_entry_arity_10210,
           spawn_static_method_ref_zero_param_with_arg_rejected_spec_stdlib_6_8) {
    auto r = runAot(kZeroParamOneArgRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kEntryArity), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kEntryArity, 10, 33));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R3 — the one-parameter entry with two spawn arguments. RED on the base:
// the call is admitted and the entry reads the packed-argument ARRAY as its
// parameter value (garbage).
BEZEL_TEST(spawn_method_ref_entry_arity_10210,
           spawn_static_method_ref_one_param_two_args_rejected_spec_stdlib_6_8) {
    auto r = runAot(kOneParamTwoArgsRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kEntryArity), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kEntryArity, 10, 33));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R4 — the instance-bound reference. RED on the base: only §30.14's
// capture-free refusal is reported; the arity of the entry is never checked.
BEZEL_TEST(spawn_method_ref_entry_arity_10210,
           spawn_instance_bound_method_ref_arity_rejected_spec_stdlib_6_8) {
    auto r = runAot(kInstanceBoundRepro);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kEntryArity), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kEntryArity, 11, 33));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
