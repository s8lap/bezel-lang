// narrow #10028 (§19.3 / §28.9, v0.361): a function-typed `case` BINDING took
// no reference of its own, so an arm that let the scrutinee's source give its
// value back called a freed closure cell: a heap-use-after-free.
//
// THE RULE. §19.3 (*Pattern binding and ownership*): a pattern binding is
// "non-destructive on the scrutinee ... the bound name is a borrow whose
// source is the scrutinee's source". §28.9: a function type is runtime
// managed, "the type's lifetime is managed by the runtime without user
// involvement", and §9.7: "runtime-managed values have unbounded lifetime by
// construction". The source letting its value go therefore cannot invalidate
// the name: the runtime keeps the closure alive while the name can read it.
//
// THE DEFECT, MEASURED on the base (r30-c1 @ caba543b5), `--sanitize=address`,
// 200 iterations: `case a[0] of var g => do a.Clear(); g(); end` reports
// "ERROR: AddressSanitizer: heap-use-after-free", freed by
// `bz_closure_release` under the collection's `Clear()` / `RemoveAt` /
// indexer store. The same through `FirstOrNull()`, through a destructured
// record component, in the expression form, and for `Dictionary` and
// `SortedDictionary` values.
//
// THE FIX. The arm takes a reference of its own for each function-typed name
// its pattern binds, where the name is bound (the DESTINATION), and gives it
// back on every arm-exit edge (`Emitter::pinFnCaseArmBindings`).
//
// ORACLE. `runAotChecked`: the checked AOT path with AddressSanitizer over
// the GENERATED module and LeakSanitizer at exit. Every row asserts the
// program's stdout and exit code and a leak count of zero, and loops 200
// times, so neither the use-after-free nor a leak of the arm's reference can
// hide.
//
// FAIL-WITHOUT / PASS-WITH. Every row is RED on the base (the
// heap-use-after-free) and GREEN with the fix.
//
// NOT IN SCOPE (measured, reported in the handback): a binding in an `async`
// / iterator body, and a typed binding (`var g: F`).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated: the sanitizer report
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
// with the program's own exit code and the exact expected output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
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

// THE ROUTE'S OWN REPRO: `case a[0] of var g`, and the arm lets the array's
// slot reference go (`Clear()`) before it calls the name. The lambda captures
// the loop variable, so the sum is 0 + 1 + ... + 199 = 19900.
//
// RED on the base: heap-use-after-free (the closure freed by the array's
// `Clear()` under the binding). GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_of_array_element_survives_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      case a[0] of var g => do a.Clear(); t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The same binding, the slot given back by `RemoveAt(0)`.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_of_array_element_survives_remove_at_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      case a[0] of var g => do a.RemoveAt(0); t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The same binding, the slot's value displaced by an indexer store.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_of_array_element_survives_overwrite_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      case a[0] of var g => do a[0] := lambda() => 0 - 5; t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The NULLABLE scrutinee: `FirstOrNull()` read, a `null` arm first, the
// binding arm second. The array's element is the last reference to a closure
// another holder made (`Fill`'s `h` is gone), so nothing else keeps it alive.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_of_first_or_null_survives_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  static method Fill(d: Array<Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(h.cb); "
        "  end Fill; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); Program.Fill(a, i); "
        "      case a.FirstOrNull() of null => t := t - 1, var g => do a.Clear(); t := t + g!(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// A NESTED binding: the name is bound by a destructuring pattern to the
// component of a record built over the element.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_destructured_component_binding_survives_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      case new R(a[0]) of R(var g) => do a.Clear(); t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// A GUARDED arm (§19.4): the guard reads the name, the arm then lets the
// source go. The reference is taken once the arm is selected.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_with_guard_survives_clear_spec_19_4) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      case a[0] of var g when g() >= 0 => do a.Clear(); t := t + g(); end, _ => t := t - 1 end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The arm RETURNS the name after the source let the value go: the caller's
// reference is taken from a live cell, and the arm's own is given back on the
// return edge.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_returned_from_arm_survives_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method Pick(a: Array<Fn>): Fn "
        "    case a[0] of var g => do a.Clear(); return g; end end case; "
        "    return lambda() => 0; "
        "  end Pick; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      var q := Program.Pick(a); "
        "      t := t + q(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The arm is left by `break` on one iteration and falls through on the
// others: every arm-exit edge gives the arm's reference back (a leak here
// would be the pin kept on the `break` edge).
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_arm_left_by_break_gives_reference_back_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      for var j in 0 ..< 3 do "
        "        case a[0] of var g => do "
        "          if j = 1 then break; end if; "
        "          a[0] := lambda() => i; "
        "          t := t + g(); "
        "        end end case; "
        "      end for; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The EXPRESSION form: the arm's value is computed by a callee that lets the
// source go before it calls the borrowed name.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_expression_binding_survives_callee_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method CC(a: Array<Fn>, g: Fn): int "
        "    a.Clear(); "
        "    return g(); "
        "  end CC; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      var n := (case a[0] of var g => Program.CC(a, g)); "
        "      t := t + n; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The expression form evaluated three times in one scope: each evaluation
// gives the previous one's reference back (a leak here would be a pin
// overwritten without its release).
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_expression_binding_in_a_loop_gives_each_reference_back_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method CS(a: Array<Fn>, g: Fn, i: int): int "
        "    a[0] := lambda() => i; "
        "    return g(); "
        "  end CS; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      var j := 0; "
        "      while j < 3 do "
        "        t := t + (case a[0] of var g => Program.CS(a, g, i)); "
        "        j := j + 1; "
        "      end while; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "59700\n");
}

// The binding's type is a bare type parameter, substituted by the function
// type: the same value, the same rule.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_at_a_type_parameter_survives_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method Use<V>(a: Array<V>, f: (V) -> int): int "
        "    case a[0] of var g => do a.Clear(); return f(g); end end case; "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      t := t + Program.Use<Fn>(a, lambda(f) => f()); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The DICTIONARY value slot, read by the indexer, over an entry that is the
// last reference to another holder's closure: the arm removes the entry.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_of_dictionary_value_survives_remove_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  static method Fill(d: Dictionary<int, Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(0, h.cb); "
        "  end Fill; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<int, Fn>(); Program.Fill(d, i); "
        "      case d[0] of var g => do var rm := d.Remove(0); t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The SortedDictionary twin (`GetOrNull`, a `null` arm first), cleared.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_case_binding_takes_reference_10028,
           case_binding_of_sorted_dictionary_value_survives_clear_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  static method Fill(d: SortedDictionary<int, Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(0, h.cb); "
        "  end Fill; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new SortedDictionary<int, Fn>(); Program.Fill(d, i); "
        "      case d.GetOrNull(0) of null => t := t - 1, var g => do d.Clear(); t := t + g!(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

}  // namespace
