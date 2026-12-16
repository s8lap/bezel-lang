// Regression test for issue #10525 — a function-typed LOCAL stored into a
// record component that is not a counted slot dangled when the local's scope
// ended (heap-use-after-free).
//
// THE RULE. §22.3 (v0.361): a `ref` argument names the caller's location, so
// a store into a component of a `ref` record formal is a store into the
// caller's record. §9.7 (v0.361): a store into a record's component replaces
// that component's value. §28.9 (v0.361), *Runtime-managed types*: a function
// value is released once, when its last holder lets go, and stays callable
// while a holder holds it — the record whose component names the value is a
// holder, so the local going out of scope does not free it.
//
// THE DEFECT. A record whose closure release is not registered (a record
// reached through a `ref` formal; a record local the escape walk declined)
// has bare-alias components, and the store of a function-typed LOCAL into one
// took no reference, because the local keeps its own scope-end release. That
// is sound only while the record's value cannot outlive the local. MEASURED on
// r30-c1 (the issue's two repros, 200 iterations): a heap-use-after-free.
//
// THE FIX. The store keeps the bare alias only where a use count proves the
// record cannot outlive the local (scanRecordFnLocalStoreAliasSafe); every
// other such store takes a reference of its own. Nothing releases it (the
// record has no registered release): a bounded leak, never a dangling cell.
//
// ORACLE. `runAotCheckedLenient`: generated-code AddressSanitizer on (a
// use-after-free fails the row as `ran == false`), LeakSanitizer off, because
// both programs leak on every arm (an unregistered record's components are
// never released — #10505) and a leak-strict oracle would pin nothing.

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
void expectNoUafAndOutput(const std::string& src, const std::string& out) {
    auto r = runAotCheckedLenient(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("heap-use-after-free") ==
                      std::string::npos);
}
}  // namespace

// The issue's first repro, verbatim: the callee stores its own local into
// the caller's record through a `ref` formal; each iteration reads it twice,
// 200 x (6 + 6) = 2400.
BEZEL_TEST(record_fn_component_local_store_10525,
           ref_record_formal_component_store_of_a_callee_local_takes_a_reference_spec_22_3_9_7_28_9) {
    expectNoUafAndOutput(
        "module P; "
        "import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Mut(ref r: B1) "
        "    var gl := lambda(x: int) => x + 5; "
        "    r.F := gl; "
        "  end Mut; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var b := new B1(); "
        "      Mut(ref b); "
        "      acc := acc + b.F(1) + b.F(1); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "2400\n");
}

// The issue's caller-side sibling, verbatim: a declined record local takes a
// function-typed local of a NESTED scope and is called after that scope
// ends. Even iterations read `gl(1)` = 3, odd ones the default `x * 2` = 2:
// 100 x 3 + 100 x 2 = 500.
BEZEL_TEST(record_fn_component_local_store_10525,
           nested_scope_local_stored_into_an_outer_declined_record_takes_a_reference_spec_9_7_28_9) {
    expectNoUafAndOutput(
        "module P; "
        "import System; "
        "record BQ "
        "  public F: (int) -> int := lambda(x: int) => x + 7; "
        "  public property P: (int) -> int := lambda(x: int) => x * 2; "
        "end BQ; "
        "public class Program "
        "  static method Touch(ref r: BQ) "
        "  end Touch; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var b := new BQ(); "
        "      Touch(ref b); "
        "      if i mod 2 = 0 then "
        "        var gl := lambda(x: int) => x * 3; "
        "        b.P := gl; "
        "      end; "
        "      acc := acc + b.P(1); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "500\n");
}
