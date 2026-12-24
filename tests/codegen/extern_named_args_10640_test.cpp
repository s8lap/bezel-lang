// fix #10640 (§22.5, v0.376): an `extern` CALL SITE binds its arguments to
// the declaration's parameters by NAME.
//
// §22.5: "naming an argument changes which parameter it binds to" — and the
// rule admits no named argument in exactly two positions ("an invocation
// through a function-typed value, and an index position"), NEITHER of which
// an extern call is. So `strcmp(b := c2, a := c1)` binds `c1` to `a` and
// `c2` to `b`, whatever order the arguments were written in.
//
// The extern call site paired the arguments with the parameters POSITIONALLY
// — the argument at the same textual index — in two places:
//
//   * SEMa: the §32.10 call-site check asked its §5.1 question of the
//     argument at the parameter's textual index, so a swapped pair was
//     refused with a diagnostic naming the WRONG argument (and a false
//     reason: the `1` that binds to `b: int` was reported as "not
//     convertible to `CString`");
//   * CODEGEN: the boundary was lowered with the arguments in their written
//     order, so the callee received the WRONG VALUE in each slot —
//     `strcmp(b := c2, a := c1)` compared "abd" with "abc" and printed the
//     swapped answer.
//
// Both halves now read ONE §22.5 binding — sema's `bindArgsToParams`
// computes it and publishes it for codegen — so the check and the lowering
// cannot disagree about which argument binds which parameter.
//
// Every observable value here is > 255 or negative, so it travels on STDOUT
// (a process exit status is 8 bits — tests/support/aot_support.hpp's
// runAotOut).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotOut;

namespace {

// The swapped pair of the SAME type: two `CString` parameters, named
// arguments in the opposite order. By name the call compares "abc" with
// "abd" (so the answer is -1); the positional pairing compared "abd" with
// "abc" (so the answer was 1).
constexpr const char* kSwappedSameType =
    "module M; "
    "extern \"libc\" public method strcmp(a: CString, b: CString): int; end; "
    "public class Program "
    "  public static method Main(): int "
    "    using var c1 := CString.From(\"abc\"); "
    "    using var c2 := CString.From(\"abd\"); "
    "    Console.WriteLine(strcmp(b := c2, a := c1)); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The swapped pair of DIFFERENT types: a `CString` parameter and an `int`
// parameter, named arguments in the opposite order. By name the call prints
// "n=42"; the positional pairing handed the `int` to the format-string slot
// (and the `CString` to the integer slot), which the §32.10 call-site check
// refused — naming the argument that binds `b: int` and reporting it as
// "not convertible to `CString`".
constexpr const char* kSwappedDifferentTypes =
    "module M; "
    "extern \"libc\" public method Printf(fmt: CString, arg: int): int "
    "    := symbol \"printf\" variadic(1); "
    "end; "
    "public class Program "
    "  public static method Main(): int "
    "    using var c := CString.From(\"n=%d\"); "
    "    Printf(arg := 42, fmt := c); "
    "    return 0; "
    "  end Main; "
    "end Program;";

}  // namespace

// fix #10640-4: a swapped pair of the SAME type — §22.5 binds the named
// argument to the parameter it names, so the comparison runs in the
// DECLARATION order and the answer is the by-name one.
//
// RED on the base: the positional pairing compared "abd" with "abc" and
// printed 1.
BEZEL_TEST(codegen_ffi_extern_named_args_10640,
           swapped_pair_of_the_same_type_binds_by_name) {
    std::string out = runAotOut(kSwappedSameType);
    BEZEL_EXPECT_EQ(out, "-1");
}

// fix #10640-5: a swapped pair of DIFFERENT types — the `int` binds the
// `int` parameter and the `CString` the `CString` parameter, so the call is
// well-formed (§32.10) and prints "n=42".
//
// RED on the base: the call was REFUSED (the §32.10 check asked its §5.1
// question of the argument at the parameter's textual index, so it compared
// the `int` with the `CString` parameter) — and with the check's pairing
// corrected but the lowering left positional, the callee would have
// received the `int` as the format string.
BEZEL_TEST(codegen_ffi_extern_named_args_10640,
           swapped_pair_of_different_types_binds_by_name) {
    std::string out = runAotOut(kSwappedDifferentTypes);
    BEZEL_EXPECT_EQ(out, "n=42");
}
