// fix #9017 (§30.1 / §14.1, v0.361): a GENERIC `async` method with an
// EXPRESSION body (`async method Inner<T>(x: T): Task<int> => 1;`) awaited
// inside another async method made the compiler emit MALFORMED IR and abort.
//
// THE DEFECT. §30.1 (v0.361): "Calling an async method begins execution
// synchronously on the calling thread until the first `await` of an
// incomplete task, at which point the method suspends and returns its `Task`
// to the caller", and "the returned task is a fresh, caller-owned value at
// every call site" — so an `async` method's result is a `Task<R>` WHATEVER
// its body form. The `=> expr` form is a shorthand for `return expr;`, not a
// different kind of method.
//
// The compiler lowered the generic method's EXPRESSION body by INLINING the
// expression into the CALLER (`emitInlineGenericMethod`'s expression-body
// arm, src/codegen/LlvmBackend_Calls2.cpp) and handing back the expression's
// own VALUE where the `Task` pointer was required. The await site then read
// that value as the Task pointer:
//
//   Call parameter type does not match function signature!
//   i32 1
//    ptr  call void @bz_task_then(i32 1, ptr @"bz$async$M.C$Main$Resume", ptr %1)
//   bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// The BLOCK-bodied twin was already correct: it takes the MONOMORPHIZATION
// route (`emitGenericSpecialization` -> `buildSpecializedMethodFn` ->
// `emitAsyncMethod`), which mints a real Task. The expression-bodied async
// method now takes the SAME route, and `buildSpecializedMethodFn`'s existing
// expression-body arm (§30.1, the non-generic twin is #799's fix in
// src/codegen/LlvmBackend_Setup.cpp) synthesizes `return <exprBody>` and
// lowers it through the async state machine.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. The rows assert
// the program's own output and exit code as well as the leak count, so a
// silent zero-fill cannot pass. The program LOOPS (200 iterations), so
// neither a leak nor a crash can hide under the sanitizer's noise.
//
// RED on the base (r30-c1 = bf90853e8): the compiler aborts with "IR
// verification failed (malformed IR emitted)" — the program never runs, so
// `ran` is false and the stdout assertion cannot hold. GREEN with the fix:
// the program prints the expected total, exits 0, and leaks nothing.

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

// THE REGRESSION ROW: the issue's own repro, verbatim, looped 200× so the
// sanitizer's leak check has something to count.
//
// The expected output is 200: each of the 200 iterations awaits the generic
// method's `=> 1` expression body and adds 1.
//
// RED on the base: the compiler aborts with "IR verification failed
// (malformed IR emitted)" — `bz_task_then(i32 1, …)` — so the program never
// runs. GREEN with the fix: it prints 200, exits 0, and leaks nothing.
BEZEL_TEST(async_generic_expression_body_9017,
           generic_async_expression_body_awaited_in_async_method_returns_a_task_spec_30_1) {
    const std::string source =
        "module M; "
        "class C "
        "  public static async method Inner<T>(x: T): Task<int> => 1; "
        "  public static async method Main(): Task<int> "
        "    var a := 0; "
        "    for var k in 0..<200 do "
        "      a := a + await Inner<int>(3); "
        "    end; "
        "    Console.WriteLine(a); "
        "    return 0; "
        "  end Main; "
        "end C;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE SAME SHAPE, A REFCOUNTED RESULT: the generic async method's
// EXPRESSION body returns a `string`, so the awaited value is a runtime-
// managed reference whose ownership travels through the new specialization
// path (§30.5 Pattern A: the awaited result is the task's result buffer).
//
// This is the ASan/LSan boundary control: a plausible wrong fix that mints
// the Task but hands the caller a BORROW of the string (or drops the task's
// own result disposer) leaks here, where the `int` row above cannot see it.
//
// RED on the base: the same IR-verification abort. GREEN with the fix: it
// prints 400 (200 × the length of "hi"), exits 0, and leaks nothing.
BEZEL_TEST(async_generic_expression_body_9017,
           generic_async_expression_body_returning_string_leaks_nothing_spec_30_1) {
    const std::string source =
        "module M; "
        "class C "
        "  public static async method Inner<T>(x: T): Task<string> => \"hi\"; "
        "  public static async method Main(): Task<int> "
        "    var a := 0; "
        "    for var k in 0..<200 do "
        "      var s := await Inner<string>(\"q\"); "
        "      a := a + s.Length; "
        "    end; "
        "    Console.WriteLine(a); "
        "    return 0; "
        "  end Main; "
        "end C;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

}  // namespace
