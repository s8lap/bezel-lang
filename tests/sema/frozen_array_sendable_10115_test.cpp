// fix #10115 (stdlib §4.19 / spec §30.14, v0.361): `isSendableType` had NO
// `FrozenArray` arm, so the built-in fell through to the function's default
// ("Other builtin types with no user TypeDecl: conservatively not sendable")
// and EVERY shape that crosses a domain boundary with a `FrozenArray<T>` was
// REJECTED.
//
// stdlib §4.19 (v0.361), verbatim: "`FrozenArray<T>` is sendable, and it is a
// member of the §28.13 `Shared`-payload synchronized set — the set's first
// member admitted by **deep immutability** rather than synchronization
// machinery (the ruling below) — so `Shared<FrozenArray<T>>` is sendable:
// clone one handle per worker domain, move the clones, and N domains read one
// buffer with zero bytes copied."
//
// spec §30.14 (v0.361), verbatim: "**Compiler-known standard-library types**
// take their sendability from the sendability statement in their own stdlib
// section, the single normative carrier of each such type's classification
// (stdlib §1 *Sendability statements*); this section states the forms, not the
// memberships."
//
// The three shapes the #10040 ruling names as the REMEDIES for a program that
// wants a frozen buffer in another domain — "pass the `FrozenArray<T>` as its
// own spawn argument", "send a `Shared<FrozenArray<T>>` clone", "or copy the
// data into a field of a sendable value type" — are the first two rows here
// (the third is refused: a record holding a `FrozenArray<T>` by borrow is
// borrow-bearing, §9.7 + §30.14's FIRST condition — row C1).
//
// ORACLE. `runAot` (the AOT pipeline). The three ADMISSION rows RUN the
// program and assert its exact stdout, its exit code and that it ran — the
// mere absence of an error would be vacuous on a program that compiles.
// 200 iterations, so the sanitizer leg sees the allocation path hundreds of
// times (a one-shot run can hide a wrong ABI).
//
// THE LEAK ORACLE. The forced-ASan leg
// (`BEZEL_AOT_FORCE_SANITIZE=address`) runs `runAot` with
// `detect_leaks=0` (tests/support/aot_support.hpp's `runProgramFill`), so
// LeakSanitizer does not run there and a leak assertion would be vacuous;
// the rows therefore assert the MEMORY-ERROR net instead (no
// "ERROR: AddressSanitizer" report), which is real in that leg and catches a
// use-after-free or an out-of-bounds read in the emitted code. The programs
// below are nonetheless LEAK-CLEAN under an LSan-on run (MEASURED with
// `bezelc --sanitize=address`, LeakSanitizer's default `detect_leaks=1`:
// no report): the source buffer is built with `new Array<int>()` + `Add`,
// the shape #6995's own control uses, so none of these rows touches
// #6995's literal-source leak (`FrozenArray<int>.From` over a
// literal-initialized `Array<int>`), nor #5350's producer-state one.
//
// ROWS.
//   R1 (RED on the base) — the issue's own shape: a `FrozenArray<int>` passed
//      as its OWN spawn argument, 200×, asserting the program's stdout, its
//      exit code and that the memory-error net stayed quiet.
//   R2 (RED on the base) — a `Shared<FrozenArray<int>>` clone as the spawn
//      argument (the §28.13 `Shared`-payload set's §4.19 member).
//   R3 (RED on the base) — a `Channel<FrozenArray<int>>` element (the §14.2
//      `where T: sendable` route to the same computation).
//   C1 (BASE-GREEN boundary control) — a record with a `FrozenArray<int>`
//      FIELD stays rejected: the field's declared type is a class, so the
//      field is borrow-carrying (§9.7), the record is borrow-bearing and §30.14's
//      FIRST condition keeps it out of the sendable set, whatever
//      `FrozenArray<T>`'s own sendability is. RED under the WRONG fix that
//      adds the arm and lets the record branch consult the field type's own
//      sendability — the shape of #10012's REFUSED commit `e40f57443`, whose
//      ASan use-after-free the review `rev-m30m34` measured
//      (`probes/u1_borrow_outlives.bzl`).
//   C2 (BASE-GREEN boundary control) — a `FrozenArray` of an element whose
//      OWN sendability is UNDECIDED stays refused: `Box<Dog>` is a generic
//      record holding a class reference, so it is not sendable (§30.14's
//      record branch), and §4.19's element restriction admits the
//      instantiation (the #9238 verdict is "Undecided" for a generic user
//      type) but does not make the element sendable. RED under the WRONG fix
//      that admits every element whose element check did not REFUSE it.
//
// Authority: stdlib §4.19, spec §30.14, §9.7, §28.13, §3.6 rule 2 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and the
// memory-error net stayed quiet (no AddressSanitizer report, no §28.9
// over-release check).
void ranClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The issue's own repro shape: a `FrozenArray<int>` passed as its OWN spawn
// argument (the first of the three remedies the #10040 ruling names). The
// buffer is created per iteration, so a frozen array the spawn arm leaked —
// or one the origin domain disposed while the worker still held it — shows up
// as 200 leaked allocations.
//
// The entry parameter is `owned` and the argument is `move`d: §30.14 says "A
// sendable class instance crosses as an **owned transfer**", and the value
// must be discharged exactly once (§28.3) — the worker's `owned` parameter is
// auto-dropped at the end of the method.
//
// The source buffer is built with `new Array<int>()` + `Add` (not a
// collection literal): #6995 measures a leak for `FrozenArray<int>.From` over
// a LITERAL-initialized `Array<int>`, and that leak is a separate, filed
// defect this commit does not own — so this row does not sit on it.
const char* kSpawnArgProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Worker\n"
    "  public static method Run(owned z: FrozenArray<int>): int\n"
    "    return z[0];\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var a := new Array<int>();\n"
    "      a.Add(i);\n"
    "      var z := FrozenArray<int>.From(a);\n"
    "      using var t := Domain.Spawn(Worker.Run, move z);\n"
    "      total := total + await t;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The second remedy: a `Shared<FrozenArray<T>>` clone — §28.13's
// `Shared`-payload synchronized set's §4.19 member ("clone one handle per
// worker domain, move the clones, and N domains read one buffer with zero
// bytes copied"). The origin's handle keeps the buffer alive; the worker's
// handle is the last to go, so the frozen storage is released exactly once.
const char* kSharedCloneProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Worker\n"
    "  public static method Run(owned s: Shared<FrozenArray<int>>): int\n"
    "    return s.Get()[0];\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var a := new Array<int>();\n"
    "    a.Add(1); a.Add(2); a.Add(3);\n"
    "    var z := FrozenArray<int>.From(a);\n"
    "    using var s := new Shared<FrozenArray<int>>(move z);\n"
    "    using var t := Domain.Spawn(Worker.Run, s.Clone());\n"
    "    var v := await t;\n"
    "    Console.WriteLine(v);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The third route to the same computation: a `Channel<FrozenArray<int>>`
// element — the §14.2 `where T: sendable` constraint, checked at the
// instantiation site.
const char* kChannelElementProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "import System.Threading;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var ch := new Channel<FrozenArray<int>>();\n"
    "    using var tx := ch.NewSender();\n"
    "    var a := new Array<int>();\n"
    "    a.Add(1); a.Add(2); a.Add(3);\n"
    "    var z := FrozenArray<int>.From(a);\n"
    "    tx.Send(move z);\n"
    "    using var got := await ch.Receive();\n"
    "    Console.WriteLine(got[0]);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// C1: a record with a `FrozenArray<int>` FIELD. §9.7: the field's declared
// type is a class, so the field is borrow-carrying and the record is
// borrow-bearing; §30.14's FIRST condition then keeps the record out of the
// sendable set, whatever `FrozenArray<T>`'s own sendability is.
const char* kRecordFieldProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public record R(A: FrozenArray<int>);\n"
    "public class Worker\n"
    "  public static method Run(r: R): int\n"
    "    return r.A.Length;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var a := new Array<int>();\n"
    "    a.Add(1); a.Add(2); a.Add(3);\n"
    "    var z := FrozenArray<int>.From(a);\n"
    "    using var t := Domain.Spawn(Worker.Run, new R(z));\n"
    "    var v := await t;\n"
    "    Console.WriteLine(v);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// C2: a `FrozenArray` over an element whose OWN sendability is UNDECIDED —
// `Box<Dog>` is a generic record holding a class reference, so it is not
// sendable (§30.14's record branch), and the #9238 element check admits the
// instantiation ("Undecided" for a generic user type) but does not make the
// element sendable. The frozen array of it is therefore not sendable either.
const char* kUndecidedElementProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public record Box<T>(V: T);\n"
    "public class Worker\n"
    "  public static method Run(owned z: FrozenArray<Box<Dog>>): int\n"
    "    return z.Length;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var d := new Dog();\n"
    "    var a := new Array<Box<Dog>>();\n"
    "    a.Add(new Box<Dog>(d));\n"
    "    var z := FrozenArray<Box<Dog>>.From(a);\n"
    "    using var t := Domain.Spawn(Worker.Run, move z);\n"
    "    var v := await t;\n"
    "    Console.WriteLine(v);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §30.14 sendability diagnostic, asserted BY TEXT so a rejection for an
// unrelated reason (a wrong arity, an unresolved name) cannot pass.
const char* kNotSendable = "Domain.Spawn argument is not sendable";

// §4.19's element-restriction diagnostic, VERBATIM as the stdlib quotes it.
const char* kElementRejected =
    "FrozenArray<T> requires a sendable value type or string";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — the issue's own shape: a `FrozenArray<int>` as its OWN spawn argument.
// RED on the base: "Domain.Spawn argument is not sendable: …" (§30.14, #600).
// 200 spawns, asserting stdout (19900 — the sum of the 200 element values
// the worker read back), the exit code, and the memory-error net.
// ---------------------------------------------------------------------------
BEZEL_TEST(frozen_array_sendable_10115,
           spawn_argument_admitted_spec_4_19) {
    auto r = runAot(kSpawnArgProgram);
    ranClean(r, 0, "19900\n");
}

// ---------------------------------------------------------------------------
// R2 — a `Shared<FrozenArray<int>>` clone as the spawn argument (§28.13's
// `Shared`-payload set, §4.19's member). RED on the base: the same
// "not sendable" diagnostic, because the §28.13 set the `Shared` arm listed
// named only Mutex / Atomic / AtomicInteger / Semaphore.
// ---------------------------------------------------------------------------
BEZEL_TEST(frozen_array_sendable_10115,
           shared_payload_clone_admitted_spec_4_19) {
    auto r = runAot(kSharedCloneProgram);
    ranClean(r, 0, "1\n");
}

// ---------------------------------------------------------------------------
// R3 — a `Channel<FrozenArray<int>>` element (the §14.2 `where T: sendable`
// route). RED on the base: "type argument `FrozenArray` of `Channel<T>` is
// not sendable" + "does not satisfy the constraint `where T: sendable`".
// ---------------------------------------------------------------------------
BEZEL_TEST(frozen_array_sendable_10115,
           channel_element_admitted_spec_4_19) {
    auto r = runAot(kChannelElementProgram);
    ranClean(r, 0, "1\n");
}

// ---------------------------------------------------------------------------
// C1 (BASE-GREEN boundary control) — a record with a `FrozenArray<int>` field
// stays rejected: the field's declared type is a class (§9.7), so the record
// is borrow-bearing and §30.14's FIRST condition keeps it out of the sendable
// set. RED under the WRONG fix that adds the arm and lets the record branch
// consult the field type's own sendability (e40f57443's shape, whose ASan
// use-after-free the review rev-m30m34 measured).
// ---------------------------------------------------------------------------
BEZEL_TEST(frozen_array_sendable_10115,
           record_field_still_refused_control_spec_9_7) {
    auto r = runAot(kRecordFieldProgram);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kNotSendable), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// ---------------------------------------------------------------------------
// C2 (BASE-GREEN boundary control) — a `FrozenArray` of an element whose own
// sendability is UNDECIDED stays refused. RED under the WRONG fix that admits
// every element the #9238 check did not REFUSE.
// ---------------------------------------------------------------------------
BEZEL_TEST(frozen_array_sendable_10115,
           undecided_element_still_refused_control_spec_4_19) {
    auto r = runAot(kUndecidedElementProgram);
    // The element restriction did NOT fire: the instantiation is admitted
    // (the #9238 verdict for a generic user type is "Undecided"), so the
    // refusal is the sendability computation's own.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kElementRejected), 0);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kNotSendable), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
