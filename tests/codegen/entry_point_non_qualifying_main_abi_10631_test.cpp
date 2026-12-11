// fix #10631 (§33.2 / §33.5, v0.361) — codegen gave the process C ABI to
// EVERY static method named `Main`, not only to the program's qualifying
// entry point, so a non-qualifying `Main` was miscompiled (malformed IR) and
// could take over the program's entry point.
//
// THE DEFECT (issue #10631, three repros, all measured on r30-c1 @ aa5c5e614).
//
// `Emitter::isMain` (src/codegen/LlvmBackend_impl.hpp) was NAME-based:
// `isMainModule_ && ms->name == "Main" && isStaticMethod(ms)`. It therefore
// admitted every static method called `Main`, and each of them was lowered
// with the PROCESS ABI — the `main` symbol and `(i32 argc, ptr argv)`:
//
//   1. an ordinary CALL to such a method → malformed IR. `C.Main` was
//      lowered as `(i32 argc, ptr argv) -> i32`, so its `n` parameter was the
//      argc POINTER and the call passed ONE argument to a TWO-parameter
//      function:
//
//        Both operands to a binary operator are not of the same type!
//          %4 = add ptr %3, i32 41
//        Function return type does not match operand type of return inst!
//          ret ptr %4
//        bezelc: codegen error: IR verification failed (malformed IR
//        emitted; see report above)
//
//   2. `Domain.Spawn(C.Main, 1)` → the same IR failure (the spawn adapter
//      lowers the entry with its LLVM arity, 2, against ONE spawn argument).
//
//   3. THE ENTRY-POINT HIJACK — a silent wrong answer, not a compile error.
//      With `C.Main(n: int)` declared BEFORE the real `D.Main`, BOTH were
//      lowered to the symbol `main`; LLVM uniquified the second to `main.2`,
//      so the FIRST definition was the one the linker picked as the process
//      entry. The program exited 7 and never printed 999: `D.Main`, the
//      program's actual entry point, did not run at all.
//
// THE SPEC. §33.2 (v0.361) admits exactly eight `Main` signatures (none /
// `int`, optionally taking `args: Array<string>`; `Task` / `Task<int>` for the
// async forms), and says: "A signature outside this set does not qualify as
// an entry point; a method named `Main` with a non-qualifying signature is an
// ordinary method." §33.5 (v0.361): "A class may still declare a
// non-qualifying `Main` alongside a qualifying one — for example, an instance
// method named `Main` does not qualify, so it does not conflict."
//
// THE FIX. "Is this method the program's entry point?" is sema's decision,
// and sema already makes it: `sema::isQualifyingMain`
// (src/sema/EntryPoint.cpp) is the §33.2 predicate that `checkEntryPoint`
// selects the program's entry point with. It is now READ by codegen
// (`Emitter::isMain`) instead of being re-derived there, so the process C ABI
// and the `main` symbol belong to the qualifying entry point and to nothing
// else.
//
// ORACLE. `runAotChecked` — the checked AOT path with AddressSanitizer over
// the GENERATED module and LeakSanitizer at exit. Every row asserts the
// program's own stdout AND its exit code (a silent wrong answer — the
// hijack — is invisible to a compile-only oracle), and the row that calls the
// ordinary method LOOPS 200 times so that a leak could not hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT: every row below is RED on the base (r30-c1 @ aa5c5e614) —
// rows 1, 2 and 5 fail to compile at all (the malformed IR above), rows 3 and
// 4 RUN THE WRONG ENTRY POINT (exit 7 / exit 5, and no output at all).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// THE ISSUE'S REPRO, VERBATIM (#10631, case 1): a static `Main` whose
// parameter is `int` — NOT one of §33.2's eight signatures, so an ordinary
// method — called from the program's real (async) entry point.
//
// Before the fix: the malformed-IR compile failure quoted in the file
// header. After it: the ordinary method is called with its DECLARED ABI, so
// `C.Main(1)` is 42.
const char* kIssueReproCall =
    R"BZL(module M;
import System;
public class C
  public static method Main(n: int): int
    return n + 41;
  end Main;
end C;
public class D
  public static async method Main(): Task<int>
    var v := C.Main(1);
    Console.WriteLine(v);
    return 0;
  end Main;
end D;
)BZL";

// The same ordinary method called 200 times from the entry point — the
// leak-amplified twin (a leak cannot hide under the sanitizer's noise at one
// call). The sum of `j + 41` for j in 0..<200 is 200 * 41 + 19900 = 28100.
//
// Before the fix: the same malformed-IR compile failure.
const char* kLoop200Call =
    R"BZL(module M;
import System;
public class C
  public static method Main(n: int): int
    return n + 41;
  end Main;
end C;
public class D
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do total := total + C.Main(j); end;
    Console.WriteLine(total);
    return 0;
  end Main;
end D;
)BZL";

// THE ISSUE'S REPRO, VERBATIM (#10631, case 3): a non-qualifying `Main`
// declared BEFORE the program's real entry point.
//
// Before the fix: the process entry was `C.Main` (the linker takes the FIRST
// `main` definition), so the program exited 7 and never printed 999 — a
// SILENT wrong answer, not a compile error. After it: `D.Main` is the entry
// point and prints 999 and exits 0.
const char* kIssueReproHijack =
    R"BZL(module M;
import System;
public class C
  public static method Main(n: int): int
    return 7;
  end Main;
end C;
public class D
  public static method Main(): int
    Console.WriteLine(999);
    return 0;
  end Main;
end D;
)BZL";

// The hijack with the non-qualifying `Main` in a NESTED class beside the
// real entry — the §33.5 shape "a class may still declare a non-qualifying
// `Main` alongside a qualifying one", one level deeper.
//
// Before the fix: the process entry was `Outer.Inner.Main` → exit 5, no
// output. After it: `Outer.Main` is the entry point.
const char* kNestedClassHijack =
    R"BZL(module M;
import System;
public class Outer
  public class Inner
    public static method Main(n: int): int
      return 5;
    end Main;
  end Inner;
  public static method Main(): int
    Console.WriteLine(123);
    return 0;
  end Main;
end Outer;
)BZL";

// THE ISSUE'S REPRO, VERBATIM (#10631, case 2): `Domain.Spawn(C.Main, 1)`.
//
// Before the fix: the spawn adapter lowered the entry with its LLVM arity
// (2 — the C ABI) against ONE spawn argument → the same malformed IR. After
// it: the entry is spawned with its DECLARED arity (1), the spawned domain
// runs the ordinary method, and the join observes its result (1 + 41 = 42).
const char* kIssueReproSpawn =
    R"BZL(module M;
import System;
public class C
  public static method Main(n: int): int
    Console.WriteLine($"in-domain {n}");
    return n + 41;
  end Main;
end C;
public class D
  public static method Main(): int
    using var t := Domain.Spawn(C.Main, 1);
    t.Wait();
    Console.WriteLine($"joined {t.Result}");
    return 0;
  end Main;
end D;
)BZL";

}  // namespace

// ===========================================================================
// A — THE REGRESSION ROWS. Every one is RED on the base (r30-c1 @ aa5c5e614)
// and GREEN with the fix.
// ===========================================================================

// The issue's case 1, verbatim: an ordinary call to a non-qualifying `Main`
// is a call to an ordinary method, with the ABI its declaration states.
BEZEL_TEST(entry_point_non_qualifying_main_abi_10631,
           ordinary_call_to_non_qualifying_main_keeps_its_abi_33_2) {
    auto r = runAotChecked(kIssueReproCall);
    expectClean(r, 0, "42\n");
}

// The leak-amplified twin: 200 ordinary calls to the non-qualifying `Main`.
BEZEL_TEST(entry_point_non_qualifying_main_abi_10631,
           ordinary_call_to_non_qualifying_main_in_a_loop_200_33_2) {
    auto r = runAotChecked(kLoop200Call);
    expectClean(r, 0, "28100\n");
}

// The issue's case 3, verbatim: a non-qualifying `Main` does NOT take the
// process entry point over from the program's qualifying one.
BEZEL_TEST(entry_point_non_qualifying_main_abi_10631,
           non_qualifying_main_does_not_take_the_process_entry_33_5) {
    auto r = runAotChecked(kIssueReproHijack);
    expectClean(r, 0, "999\n");
}

// The same, with the non-qualifying `Main` in a nested class.
BEZEL_TEST(entry_point_non_qualifying_main_abi_10631,
           nested_class_non_qualifying_main_does_not_take_the_process_entry_33_5) {
    auto r = runAotChecked(kNestedClassHijack);
    expectClean(r, 0, "123\n");
}

// The issue's case 2, verbatim: `Domain.Spawn` of a non-qualifying `Main`
// spawns it with its DECLARED arity.
BEZEL_TEST(entry_point_non_qualifying_main_abi_10631,
           domain_spawn_of_non_qualifying_main_uses_its_arity_30_14) {
    auto r = runAotChecked(kIssueReproSpawn);
    expectClean(r, 0, "in-domain 1\njoined 42\n");
}
