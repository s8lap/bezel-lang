// Spec-derived regression tests for #10793 / §17.4 / §8.6 / §7.2 / §35.9:
// `o as Shape` (Shape a CHOICE) unboxes a boxed choice from an Object to the
// nullable choice `Shape?`.
//
// THE RULE. §17.4 (v0.363): "**`as` on value types.** When the target type is
// a value type, `x as T` produces `T?`: the boxed `Object`-or-interface input
// is unboxed to the value type if compatible, and the result is `null`
// otherwise. … The result type of `as` is always nullable, independent of
// whether the target is a value or reference type." §8.6 (v0.363): "the
// wrapper's payload is fixed at boxing: a value enters a box by being copied
// in and leaves it by being read out — … an unboxing `as`". A choice is a
// value type (§12.7's value-typed operands list), and §7.2 / §35.9 give its
// nullable form the TAGGED carrier `{i8 hasValue, choiceStruct}` (the shape
// `lowerTypeRef(Shape?)` produces — #2447's `isNullableChoiceTy`).
//
// THE DEFECT. The `as` unbox arm of `Emitter::lowerTypeTest`
// (src/codegen/LlvmBackend_Layout.cpp) builds the result for a value-type
// target. Its TAGGED-CARRIER sub-arm listed Primitive / Record / Enum /
// value-builtin — but NOT Choice — so a choice target fell through to the
// "other boxable value kinds" arm, which returns the BARE choice struct
// (`{i32 tag, case0, case1}`), a value of a type the expression does not
// have.
//
// MEASURED on the base (r30-c1 @ 534231a4a), one defect and three faces:
//   * `var s := o as Shape; s <> null` -> MALFORMED IR: the nullable test
//     read the choice struct's i32 TAG as the i8 hasValue flag
//     ("icmp ne i32 %has.val8, i8 0") — the compiler's own verifier
//     rejected the module;
//   * `(o as Shape)!` -> bezelc SIGSEGV (exit 139) in `emitChoiceToString`:
//     the `!` unwrap read the struct's field 1 (the first case's payload
//     slot) as the choice value, and the extractvalue's index was out of
//     range;
//   * `var s := x as Shape; case s of Circle(r) => r, …` -> bezelc SIGSEGV
//     (exit 139) in `patternMatches`: `nullablePrimValue` unwrapped that
//     same field and the `extractvalue` index was out of range.
//
// THE FIX. The choice joins the tagged-carrier family, so the `as` result is
// the `{i8 hasValue, choiceStruct}` carrier §7.2 / §35.9 give `Shape?` —
// the very shape `lowerTypeRef(Shape?)` produces, and the one every `<> null`
// / `!` / `case` site already reads.
//
// ORACLE. `runAot` for the behaviour rows; the leak row uses
// `runAotChecked` (the checked AOT path with the AddressSanitizer pass over
// the GENERATED module and LeakSanitizer at exit). Every row asserts the
// program's own stdout and exit code, so a silent zero-fill cannot pass, and
// the leak row LOOPS 200 times inside the program, so a per-iteration leak
// cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (r30-c1 @
// 534231a4a): rows 1 and 2 crash the COMPILER (exit 139 — `ran == false`),
// rows 3 and 4 emit malformed IR the verifier rejects (`ran == false`), and
// row 5 (the leak row) crashes the compiler the same way row 1 does.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// A choice with a payload, and one without.
const char* kShape =
    "module T; import System; "
    "public choice Shape Circle(radius: int), Square(side: int); end Shape; "
    "public choice Flag On, Off; end Flag; ";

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

// The program ran to completion: it compiled, it exited with the program's
// own exit code, and it printed exactly the expected output.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// THE ISSUE'S FIRST SPELLING: `(o as Shape)!` on a local `Object`. §17.4:
// the `!` reads the payload out of the nullable carrier, so the choice value
// reaches the console — and its §8.5 ToString.
//
// RED on the base (r30-c1 @ 534231a4a): bezelc SIGSEGV (exit 139) in
// `emitChoiceToString` — the compiler crashed, so `ran == false`.
BEZEL_TEST(choice_as_cast_10793,
           as_unbox_bang_prints_choice_spec_17_4_8_6) {
    const std::string source =
        "module T; import System; "
        "public choice Shape Circle(radius: int), Square(side: int); end Shape; "
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := Shape.Circle(3); "
        "    Console.WriteLine((o as Shape)!); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 0, "Shape.Circle(radius: 3)\n");
}

// THE ISSUE'S SECOND SPELLING: `x as Shape` at an `Object` PARAMETER, read
// back through a `case` over the nullable choice.
//
// RED on the base (r30-c1 @ 534231a4a): bezelc SIGSEGV (exit 139) in
// `patternMatches` — the compiler crashed, so `ran == false`.
BEZEL_TEST(choice_as_cast_10793,
           as_unbox_case_over_nullable_choice_spec_17_4_35_5) {
    const std::string source =
        "module T; import System; "
        "public choice Shape Circle(radius: int), Square(side: int); end Shape; "
        "public class M "
        "  public static method Radius(x: Object): int "
        "    var s := x as Shape; "
        "    return (case s of Circle(r) => r, Square(w) => w, _ => -1); "
        "  end Radius; "
        "end M; "
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := Shape.Circle(3); "
        "    Console.WriteLine(M.Radius(o)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 0, "3\n");
}

// A FAILED cast — the Object holds a boxed int, not a choice — yields a null
// `Shape?` (§17.4: "the result is `null` otherwise"). The unbox is guarded,
// not a crash.
//
// RED on the base (r30-c1 @ 534231a4a): the `s <> null` test read the bare
// choice struct's i32 tag as the i8 hasValue flag, and the compiler's own
// verifier rejected the module ("icmp ne i32 %has.val8, i8 0") — `ran ==
// false`.
BEZEL_TEST(choice_as_cast_10793, as_failed_cast_is_null_spec_17_4) {
    const std::string source =
        std::string(kShape) +
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := 42; "
        "    var s := o as Shape; "
        "    return (if s <> null then 7 else 0); "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 0, "");
}

// The same for a NULL operand: `null as Shape` is null (§12.7's null test;
// §17.4's failed cast).
//
// RED on the base (r30-c1 @ 534231a4a): malformed IR — `ran == false`.
BEZEL_TEST(choice_as_cast_10793, as_null_operand_is_null_spec_17_4) {
    const std::string source =
        std::string(kShape) +
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := null; "
        "    var s := o as Shape; "
        "    return (if s <> null then 7 else 0); "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 0, "");
}

// A choice with NO payload carries the same carrier (§35.13 leaves a choice's
// in-memory layout implementation-defined; the carrier's shape is the
// implementation's, the value-type semantics are the spec's).
//
// RED on the base (r30-c1 @ 534231a4a): malformed IR / a compiler crash —
// `ran == false`.
BEZEL_TEST(choice_as_cast_10793, as_unbox_choice_without_payload_spec_35_13) {
    const std::string source =
        std::string(kShape) +
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := Flag.On; "
        "    var s := o as Flag; "
        "    Console.WriteLine(s!); "
        "    return (if s <> null then (case s of On => 1, Off => 0, _ => -1) "
        "            else -1); "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 1, "Flag.On\n");
}

// AN OWNING CHOICE as the cast TARGET. §35.4 rule 1: "A choice is owning if
// any case has a payload field marked `owned`" — and §8.6 / §15.3: a move-only
// value cannot be boxed, so an Object never holds an owning choice. The cast
// is therefore always null, and the `case` over the nullable choice matches
// its `_` arm (§19.6's explicit-null arm).
//
// RED on the base (r30-c1 @ 534231a4a): bezelc SIGSEGV (exit 139) in
// `patternMatches` — the compiler crashed, so `ran == false`.
BEZEL_TEST(choice_as_cast_10793,
           as_unbox_owning_choice_target_is_null_spec_35_4_8_6) {
    const std::string source =
        "module T; import System; "
        "public class Widget "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Widget; "
        "public choice Shape Circle(owned w: Widget), Square(side: int); "
        "end Shape; "
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := 42; "
        "    var s := o as Shape; "
        "    Console.WriteLine((case s of Circle(w) => 1, Square(i) => 2, _ => 0)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 0, "0\n");
}

// The NARROWED carrier: `if o is Shape then o as Shape …` — §12.7's
// "Narrowing at an `Object` or interface location": the narrowed binding reads
// the box's payload, and the `as` over that value is the §12.7
// "statically true" answer (the value wrapped as `T?`).
//
// RED on the base (r30-c1 @ 534231a4a): bezelc SIGSEGV (exit 139) — the
// compiler crashed, so `ran == false`.
BEZEL_TEST(choice_as_cast_10793,
           as_unbox_over_narrowed_choice_carrier_spec_12_7) {
    const std::string source =
        std::string(kShape) +
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := Shape.Circle(3); "
        "    if o is Shape then "
        "      var s := o as Shape; "
        "      Console.WriteLine(s <> null); "
        "      Console.WriteLine(s!); "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAot(source);
    didNotCrash(r, 0, "True\nShape.Circle(radius: 3)\n");
}

// THE LEAK ROW. The `as` result is a BORROW of the operand (§17.4: "the
// result is additionally a borrow of `x`"), so the unbox must neither
// release the payload it copied out nor leak the box it read from. The
// program loops 200 times, so a per-iteration leak cannot hide under the
// sanitizer's noise.
//
// RED on the base (r30-c1 @ 534231a4a): bezelc SIGSEGV (exit 139) — the
// compiler crashed, so `ran == false`.
BEZEL_TEST(choice_as_cast_10793, as_unbox_borrow_no_leak_200x_spec_17_4) {
    const std::string source =
        "module P; import System; "
        "public choice Shape Circle(label: string), Square(side: int); "
        "end Shape; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var o: Object := Shape.Circle(\"x\"); "
        "      var s := o as Shape; "
        "      if s <> null then "
        "        var u := s!; "
        "        acc := acc + (case u of Circle(l) => l.Length, Square(w) => w); "
        "      end; "
        "    end for; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    JitResult r = runAotChecked(source);
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}
