// narrow #10028 (§28.9 / §9.7, v0.361): a record component built from a
// BORROWED function-value read (`new R(a[0])`) took no reference of its own,
// so the record's component named the collection slot's reference and the
// collection's `Clear()` freed the closure under it: a heap-use-after-free.
//
// THE RULE. §28.9: a function type is runtime managed, "the type's lifetime
// is managed by the runtime without user involvement"; §9.7: a function-
// typed field does not make a record borrow-bearing, "because runtime-managed
// values have unbounded lifetime by construction". A component that names a
// function value therefore keeps that value alive for as long as the record
// can read it, whatever its source does.
//
// THE DEFECT, MEASURED on the base (r30-c1 @ caba543b5), `--sanitize=address`,
// 200 iterations: `var r := new R(a[0]); a.Clear(); r.F()` reports "ERROR:
// AddressSanitizer: heap-use-after-free", freed by `bz_closure_release` under
// the array's `Clear()` / `RemoveAt` / indexer store. The same through
// `First()`, `FirstOrNull()!`, a class field read, a nested construction,
// and a `Dictionary` / `SortedDictionary` value.
//
// THE FIX. The construction's store takes a reference for a borrowed-read
// argument (`protoRecordAdopt`) wherever the record local is one whose
// components the compiler releases at the local's scope end (the closure
// release's escape walk), so the pair is balanced: the reference is taken at
// the DESTINATION and given back when the record's scope ends.
//
// ORACLE. `runAotChecked`: the checked AOT path with AddressSanitizer over
// the GENERATED module and LeakSanitizer at exit. Every row asserts the
// program's stdout and exit code and a leak count of zero, and loops 200
// times.
//
// FAIL-WITHOUT / PASS-WITH. Every row is RED on the base (the
// heap-use-after-free) and GREEN with the fix.
//
// NOT IN SCOPE (measured, reported in the handback): a record local the
// escape walk does not admit (assigned after its declaration, passed to a
// call, returned), a `with` expression, a named argument, a nullable
// function-typed component, and an `async` / iterator body.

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

// THE ROUTE'S OWN REPRO: `var r := new R(a[0])`, and the array lets its slot
// reference go (`Clear()`) before the component is called.
//
// RED on the base: heap-use-after-free (the closure freed by the array's
// `Clear()` under the record's component). GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_array_element_survives_clear_spec_28_9) {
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
        "      var r := new R(a[0]); "
        "      a.Clear(); "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The same construction, the slot given back by `RemoveAt(0)`.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_array_element_survives_remove_at_spec_28_9) {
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
        "      var r := new R(a[0]); "
        "      a.RemoveAt(0); "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The same construction, the slot's value displaced by an indexer store.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_array_element_survives_overwrite_spec_28_9) {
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
        "      var r := new R(a[0]); "
        "      a[0] := lambda() => 0 - 5; "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The builtin element-access CALL spelling (`First()`) as the argument.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_first_survives_clear_spec_28_9) {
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
        "      var r := new R(a.First()); "
        "      a.Clear(); "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The nullable read asserted non-null (`FirstOrNull()!`) as the argument,
// over an element that is the last reference to another holder's closure.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_first_or_null_survives_clear_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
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
        "      var r := new R(a.FirstOrNull()!); "
        "      a.Clear(); "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// TWO borrowed reads in one construction: each component takes its own
// reference and the record's scope end gives both back.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_two_components_from_array_elements_survive_clear_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R3(F: Fn, G: Fn); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      a.Add(lambda() => i + 1000); "
        "      var r := new R3(a[0], a[1]); "
        "      a.Clear(); "
        "      t := t + r.F() + r.G() - 1000; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "39800\n");
}

// A borrowed read BESIDE a +1 producer: the producer's component adopts the
// producer's reference, the borrowed read's takes its own.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_borrowed_and_fresh_components_survive_clear_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R3(F: Fn, G: Fn); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      var r := new R3(a[0], lambda() => i); "
        "      a.Clear(); "
        "      t := t + r.F() + r.G() - i; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The borrowed read is the argument of a NESTED construction.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_nested_component_from_array_element_survives_clear_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public record R2(A: R, N: int); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); a.Add(lambda() => i); "
        "      var r := new R2(new R(a[0]), 1); "
        "      a.Clear(); "
        "      t := t + r.A.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The borrowed read is a CLASS FIELD read, and the field is then stored over
// (the store gives back the value it displaces).
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_class_field_survives_field_store_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var h := new H(i); "
        "      var r := new R(h.cb); "
        "      h.cb := lambda() => 0; "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// A COPY of such a record (`var c := r;`): the copy's component is a slot of
// its own (§9.7) and stays valid after the source let the value go.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_copy_of_borrowed_built_record_survives_clear_spec_28_9) {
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
        "      var r := new R(a[0]); "
        "      var c := r; "
        "      a.Clear(); "
        "      t := t + c.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The record's scope is left by `break` on one iteration: every exit edge
// gives the component's reference back.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_built_in_a_loop_left_by_break_gives_reference_back_spec_28_9) {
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
        "      for var j in 0 ..< 3 do "
        "        var r := new R(a[0]); "
        "        if j = 1 then break; end if; "
        "        a[0] := lambda() => i; "
        "        t := t + r.F(); "
        "      end for; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The DICTIONARY value slot read by the indexer, over an entry that is the
// last reference to another holder's closure.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_dictionary_value_survives_clear_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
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
        "      var r := new R(d[0]); "
        "      d.Clear(); "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The SortedDictionary twin (`GetOrNull(0)!`), the entry removed.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_record_component_takes_reference_10028,
           record_component_from_sorted_dictionary_value_survives_remove_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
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
        "      var r := new R(d.GetOrNull(0)!); "
        "      var rm := d.Remove(0); "
        "      t := t + r.F(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

}  // namespace
