// Codegen — a method whose declared return type is `Object` and which returns
// a LOCAL `string` by name freed the very string it handed back: the caller's
// `Object` dangled (heap-use-after-free). §28.9 (Runtime-managed types),
// §8.6 (a reference type is not boxed), §17.8 (the null-forgiving operator),
// §28.3 (local variables, ownership, and borrows), v0.361.
//
// THE DEFECT (issue #10773, a #8537 residual). #8537 made the `Object`-typed
// return of a string MINT the caller's reference — the callee retains at the
// read site, so the caller owns a reference of its own. Its exclusions skip a
// local returned BY NAME: `mintObjectReturnStringRef` read such a local as
// "the escape walk left it unreleased, so the return TRANSFERS its +1 and no
// mint is needed". The walk's verdict is not the last word on whether the
// local's reference is dropped at scope end: the returned-by-name arms
// (#9727 `capturedStringReturnedOwned`, #9754 `capturedStringReturnedEscaping`,
// #9772 `capturedStringReturnedCellOwned`) arm a scope-end release for that
// local ANYWAY, and every one of them makes `returnedStringLocalOwnsPlusOne`
// answer false — the reference is RELEASED, not transferred. So the `Object`-
// typed return minted NOTHING while the callee's scope-end release still fired:
// the callee freed the only reference it had, and the caller kept using the
// value.
//
// The `string`-typed twin of the same body is correct: it mints AND releases,
// so the caller's reference survives the callee's exit.
//
// MEASURED on the base (r30-c1 7fffdcc4b), `bezelc --sanitize=address`, 200
// iterations: `ERROR: AddressSanitizer: heap-use-after-free`, READ of size 8
// in `bz$P.Program$Step$int` (the caller reading the value), freed by
// `bz$P.Program$Mk$int` (the callee's scope-end release), allocated in
// `bz$P.Program$Mk$int`.
//
// THE FIX. The `Object`/interface-typed return of a statically-`string` local
// returned by name now takes the reference the `string`-typed return takes:
// the callee retains at the read site, and its own scope-end release balances
// it.
//
// The caller of an `Object`-returning method cannot release the result (it
// does not know it is a string), so the minted reference is never dropped:
// the documented residual LEAK of a string behind an `Object` erasure (#5059,
// #8459), never a dangling read — the same trade #8537's rows make
// (tests/codegen/object_string_return_mint_8537_test.cpp). So this row runs
// on `runAotCheckedLenient` (ASan armed, LSan off), asserts the exact stdout
// and the exit code, and asserts no toolchain skip before any guard that could
// absorb it.

#include <string>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedLenient;

namespace {

// The issue's own repro (R47 census lane `r47-mv-p05`, probes/misc/os_b.bzl):
// 200 iterations, each building one string and handing it back through an
// `Object`.
constexpr int kIterations = 200;

// The issue's program, verbatim apart from the loop bound being written out.
const char* kProgram =
    "module P; "
    "import System; "
    "public class Program "
    "  static method Mk(i: int): Object "
    "    var s := i.ToString() + \"x\"; return s; "
    "  end Mk; "
    "  static method Step(i: int): int "
    "    var h: Object := Mk(i); "
    "    return h.ToString().Length; "
    "  end Step; "
    "  public static method Main(): int "
    "    var tot := 0; "
    "    for var j in 0..<200 do tot := tot + Step(j); end; "
    "    Console.WriteLine(tot); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// Sum over i in 0..199 of (i.ToString() + "x").Length: 10 two-char, 90
// three-char, 100 four-char strings = 20 + 270 + 400 = 690.
const char* kExpected = "690\n";

}  // namespace

// The issue's own shape: a method returning `Object` from a local string.
// RED on the base (heap-use-after-free), GREEN with the fix (no ASan report).
BEZEL_TEST(object_string_return_local_mint_10773,
           issue_10773_method_returning_object_from_local_string_spec_28_9_8_6) {
    JitResult r = runAotCheckedLenient(kProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    if (!r.ran) return;
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, kExpected);
}
