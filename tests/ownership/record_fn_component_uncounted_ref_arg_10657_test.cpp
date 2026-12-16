// Regression test for issue #10657 — a `ref` argument naming a function-typed
// record component that is NOT a counted +1 slot: the callee's store released
// a cell the location did not own (heap-use-after-free).
//
// THE RULE. §22.3 (v0.361): a `ref` argument naming a writable field is a true
// alias — "callee writes are visible through the caller's location
// immediately" — and the callee's store replaces that location's value. §9.7
// (v0.361): "records support only copy semantics". §28.9 (v0.361): a function
// value is released once, when its LAST holder lets go.
//
// THE DEFECT. The store through a function-typed `ref`/`out` formal releases
// the value it displaces ("a function-typed `ref`/`out` formal aliases a +1
// slot whatever the callee is"). A record component is such a slot only when
// its record's closure release is registered (the lane-G family). The
// component of a NESTED record (`c.Inner.F`) never is: the copy `var c := b;`
// took no reference for it, so the callee released the one reference `b` and
// `c` shared. MEASURED on r30-c1: a heap-use-after-free in `main`.
//
// THE FIX. The caller gives such a location a reference of its own before the
// call, so the callee's release gives back exactly that one. Nothing releases
// the value the callee leaves there (the record has no registered release): a
// bounded leak, never a dangling cell.
//
// ORACLE. `runAotCheckedLenient`: generated-code AddressSanitizer on (a
// use-after-free fails the row as `ran == false`), LeakSanitizer off, because
// the program leaks on every arm (the nested record's components are never
// released — #10505's nested-record residue) and a leak-strict oracle would
// pin nothing.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotCheckedLenient;

namespace {
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}
}  // namespace

// The issue's repro 1, verbatim: `c.Inner.F(1)` = 6 (the callee's lambda),
// `b.Inner.F(1)` = 2 (the source's default), 200 x 8 = 1600.
BEZEL_TEST(record_fn_component_uncounted_ref_arg_10657,
           ref_argument_naming_a_nested_records_fn_component_takes_its_own_reference_spec_22_3_28_9) {
    const std::string src =
        "module P; "
        "import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "record Outer "
        "  public Inner: B1 := new B1(); "
        "end Outer; "
        "public class Program "
        "  public static method Mut(ref f: (int) -> int) "
        "    f := lambda(x: int) => x + 5; "
        "  end Mut; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var b := new Outer(); "
        "      var c := b; "
        "      Mut(ref c.Inner.F); "
        "      acc := acc + c.Inner.F(1) + b.Inner.F(1); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotCheckedLenient(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1600\n");
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("heap-use-after-free") ==
                      std::string::npos);
}
