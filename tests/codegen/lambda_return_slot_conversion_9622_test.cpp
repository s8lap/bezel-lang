// Regression tests for #9622 — an UN-ASCRIBED lambda literal whose body's
// type CONVERTS to the target's return slot (a nullable wrap, an interface
// box) was admitted and then lowered with the BODY's representation, while
// every caller of the function value read the DECLARED slot's: garbage
// (`() -> N?` over a record body) or a SEGV (`() -> IShow` over a record
// body).
//
// Spec (v0.360):
//   §27.3 *Admission at a target-typed non-call position*: "A lambda literal
//    at a position that supplies a function-typed target other than a call
//    argument — the initializer of a declared function-typed local or field,
//    an assignment to a function-typed location, a `return` against a
//    declared function-typed return type — is admitted under the
//    argument-position rule … the body is typed, and its inferred return type
//    must equal the target's return slot or implicitly convert to it (§5.1);
//    otherwise the lambda is a compile error at the position (`var f: (int)
//    -> long := lambda(x) => x * 2;` is admitted, the `int` body widening to
//    `long`)."
//   §27.1.1 (last paragraph): "the admission of a lambda literal at a
//    target-typed non-call position (§27.3) is the one other site-typed
//    bridge — the literal, like a formed reference, is typed at the site: its
//    body's inferred return type converts to the target's return slot under
//    §5.1, while a written parameter type or return ascription is judged as a
//    value's slot under this subsection". The ASCRIBED spelling is refused
//    (`lambda(): N => n` against `() -> N?`); the UNASCRIBED one is admitted
//    WITH the conversion.
//   §7.2: a value converts to its nullable form by wrapping; §8.6: "When a
//    value type is used where `Object` (or an interface implemented by the
//    value type) is expected, the value is **boxed**".
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 259048406, with
// `scripts/agent_check.sh --probe --asan`): `lambda() => this` / `lambda() =>
// self` returned from a method declared `() -> N?` printed garbage (846446611,
// 616546323, ...), and the same at `() -> IShow` died with an AddressSanitizer
// SEGV in `main`.
//
// CAUSE. The `return <lambda>;` statement and the arrow body `=> <lambda>`
// threaded NO expected function type into `lowerLambda` (the local-initializer
// and call-argument arms do), so the closure's LLVM return type came from the
// body (`%record.N`) instead of the declared slot (`{i8, %record.N}` / `ptr`).
// Separately, a value-typed body at an `Object` / interface slot was never
// boxed inside the lambda.
//
// KNOWN, SEPARATE: the §8.6 box the lambda mints for an interface / `Object`
// slot is never released by the CALLER of the function value (24 B per call) —
// the same box-return sink pairing a method's own arrow body has
// (`method AsI(): IShow => this;` leaks identically on the base): #9543
// lane C. The rows below therefore run on `runAot` (leaks off) for the
// interface shapes; only the nullable-wrap shape, which mints nothing, is on
// the leak-checked oracle.
//
// FAIL-WITHOUT / PASS-WITH: every row is RED on the base compiler (garbage,
// SEGV, or an IR-verifier abort); the verdicts are in the commit message.
//
// per §5.1, §7.2, §8.6, §27.1.1, §27.3 (v0.360)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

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

}  // namespace

// ---- ROW 1: the issue's `lambda() => this` nullable-wrap repro (p21) ----
//
// `() -> N?` over a record body: the closure must return the wrapped `N?`
// (§27.3: the body converts to the slot under §5.1 / §7.2).
//
// RED on the base: the caller read the bare record as the `{i8, N}` carrier
// and printed garbage.
BEZEL_TEST(lambda_return_slot_conversion_9622,
           nullable_wrap_expression_body_this_spec_27_3_7_2) {
    didNotCrash(runAot(
        "module M; "
        "public record N(Age: int) "
        "  public method Maybe(): () -> N? => lambda() => this; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(8); "
        "    var r := n.Maybe()(); "
        "    if r <> null then Console.WriteLine(r!.Age); end; "
        "  end Main; "
        "end Program;"),
        0, "8\n");
}

// ---- ROW 2: the issue's local-capture nullable-wrap repro (q1) ----
//
// The `return lambda() => self;` STATEMENT spelling, over a captured local.
//
// RED on the base: garbage.
BEZEL_TEST(lambda_return_slot_conversion_9622,
           nullable_wrap_return_statement_local_spec_27_3_7_2) {
    didNotCrash(runAot(
        "module M; "
        "public record N(Age: int) "
        "  public method Maybe(): () -> N? "
        "    var self := this; "
        "    return lambda() => self; "
        "  end Maybe; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(8); "
        "    var r := n.Maybe()(); "
        "    if r <> null then Console.WriteLine(r!.Age); end; "
        "  end Main; "
        "end Program;"),
        0, "8\n");
}

// ---- ROW 3: the BLOCK-BODIED lambda at a nullable slot ----
//
// The same conversion through a block body's `return e;`.
//
// RED on the base: garbage.
BEZEL_TEST(lambda_return_slot_conversion_9622,
           nullable_wrap_block_body_lambda_spec_27_3_7_2) {
    didNotCrash(runAot(
        "module M; "
        "public record N(Age: int) end N; "
        "public class Program "
        "  static method Mk(n: N): () -> N? "
        "    return lambda() => do return n; end; "
        "  end Mk; "
        "  public static method Main() "
        "    var n := new N(8); "
        "    var r := Mk(n)(); "
        "    if r <> null then Console.WriteLine(r!.Age); end; "
        "  end Main; "
        "end Program;"),
        0, "8\n");
}

// ---- ROW 4: 200 iterations of the nullable wrap, leak-checked ----
//
// The wrap mints nothing, so the row is leak-checked: a per-call leak would
// show under LSan. Sum of 1000..1199 = 219900.
//
// RED on the base: garbage values.
BEZEL_TEST(lambda_return_slot_conversion_9622,
           nullable_wrap_loop_200_spec_27_3_7_2) {
    expectClean(runAotChecked(
        "module M; "
        "public record N(Age: int) "
        "  public method Maybe(): () -> N? => lambda() => this; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var n := new N(i + 1000); "
        "      var r := n.Maybe()(); "
        "      if r <> null then total := total + r!.Age; end; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;"),
        0, "219900\n");
}

// ---- ROW 5: the issue's `lambda() => this` interface-box repro (p16) ----
//
// `() -> IShow` over a record body: §8.6 boxes the value at the slot.
//
// RED on the base: an AddressSanitizer SEGV in `main`.
BEZEL_TEST(lambda_return_slot_conversion_9622,
           interface_box_expression_body_this_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module M; "
        "public interface IShow "
        "  method Show(): string; "
        "end IShow; "
        "public record N(Age: int): IShow "
        "  public method Show(): string => \"N\" + Age.ToString(); "
        "  public method AsI(): () -> IShow => lambda() => this; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(4); "
        "    Console.WriteLine(n.AsI()().Show()); "
        "  end Main; "
        "end Program;"),
        0, "N4\n");
}

// ---- ROW 6: the issue's local-capture interface-box repro (q3) ----
//
// RED on the base: an AddressSanitizer SEGV in `main`.
BEZEL_TEST(lambda_return_slot_conversion_9622,
           interface_box_return_statement_local_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module M; "
        "public interface IShow "
        "  method Show(): string; "
        "end IShow; "
        "public record N(Age: int): IShow "
        "  public method Show(): string => \"N\" + Age.ToString(); "
        "  public method AsI(): () -> IShow "
        "    var self := this; "
        "    return lambda() => self; "
        "  end AsI; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(4); "
        "    Console.WriteLine(n.AsI()().Show()); "
        "  end Main; "
        "end Program;"),
        0, "N4\n");
}

// ---- ROW 7: the same box at a LOCAL initializer's target, and at a block
// body ----
//
// §27.3 names the declared local's initializer as the same position, and the
// block body's `return e;` as the same conversion.
//
// RED on the base: a SEGV (the local-initializer arm already threaded the
// target but the lambda never boxed its body).
BEZEL_TEST(lambda_return_slot_conversion_9622,
           interface_box_local_initializer_and_block_body_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module M; "
        "public interface IShow "
        "  method Show(): string; "
        "end IShow; "
        "public record N(Age: int): IShow "
        "  public method Show(): string => \"N\" + Age.ToString(); "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(4); "
        "    var f: () -> IShow := lambda() => n; "
        "    var g: () -> IShow := lambda() => do return n; end; "
        "    Console.WriteLine(f().Show()); "
        "    Console.WriteLine(g().Show()); "
        "  end Main; "
        "end Program;"),
        0, "N4\nN4\n");
}

// ---- ROW 8: the `Object` slot ----
//
// §8.6's other box target: a value-typed body (`int`) at a `() -> Object`
// slot is boxed.
//
// RED on the base: the compiler ABORTED (IR verifier: `ret i32 5` into a
// `ptr` function).
BEZEL_TEST(lambda_return_slot_conversion_9622,
           object_box_expression_body_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module M; "
        "public class Program "
        "  static method Mk(): () -> Object => lambda() => 5; "
        "  public static method Main() "
        "    Console.WriteLine(Mk()().ToString()); "
        "  end Main; "
        "end Program;"),
        0, "5\n");
}
