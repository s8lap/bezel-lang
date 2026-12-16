// narrow #10028 (§22.3 / §28.9, stdlib §4.8, v0.361): `Dictionary<K, F>` /
// `SortedDictionary<K, F>` `TryGetValue(k, out v)` at a function type `F`
// wrote the table's stored closure into the recipient with a plain store, so
// a recipient that releases its slot gave back the TABLE's reference.
//
// THE RULE. Stdlib §4.8: `TryGetValue(key: K, out value: V?): bool` is a
// lookup ("false path assigns null"); the table still holds its value after
// it. §22.3: `out` is "copy-out-on-normal-return". §28.9: a function type is
// runtime managed, and §9.7: "runtime-managed values have unbounded lifetime
// by construction". The recipient's copy is therefore a reference of its own.
//
// THE DEFECT, MEASURED on the base (r30-c1 @ caba543b5), `--sanitize=address`,
// 200 iterations:
//  * `var v: F? := null; d.TryGetValue(0, out v); v!()` with the source alive
//    and nothing mutated: "refcount over-release (closure) — two releases for
//    one reference" (the runtime's §28.9 check);
//  * `if d.TryGetValue(0, out var g) then d.Clear(); g!(); end if`: "ERROR:
//    AddressSanitizer: heap-use-after-free";
//  * a recipient that held a value, on a miss: the displaced closure leaked.
//
// THE FIX. A recipient slot that holds +1 (a function-typed local, a class
// field, an enclosing `ref` / `out` parameter, a capture cell) takes a
// reference for the value written and gives back the one displaced
// (`beginTryOutFnWrite` / `finishTryOutFnWrite`), and the inline `out var`
// recipient is such a local (`ensureOutVarSlots`).
//
// ORACLE. `runAotChecked`: the checked AOT path with AddressSanitizer over
// the GENERATED module and LeakSanitizer at exit. Every row asserts the
// program's stdout and exit code and a leak count of zero, and loops 200
// times.
//
// FAIL-WITHOUT / PASS-WITH. Every row is RED on the base and GREEN with the
// fix; each row's comment names what the base reports.
//
// NOT IN SCOPE (measured, reported in the handback): a by-value parameter as
// the recipient, an `async` / iterator body's inline recipient, and the
// `Queue` / `Stack` `TryPeek` / `TryPop` / `TryDequeue` outs.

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

// THE COMMON SPELLING: `if d.TryGetValue(0, out var g) then ...`, and the
// branch clears the table before it calls the recipient. The entry is the
// last reference to another holder's closure.
//
// RED on the base: heap-use-after-free (the closure freed by the table's
// `Clear()` under the recipient). GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_out_var_survives_clear_stdlib_4_8) {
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
        "      if d.TryGetValue(0, out var g) then "
        "        d.Clear(); "
        "        t := t + g!(); "
        "      end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// NOTHING IS MUTATED and the source is alive: a declared function-typed
// local as the recipient. The local releases its slot at scope end, and the
// base's plain store had taken no reference for it.
//
// RED on the base: the runtime's §28.9 over-release check ("two releases for
// one reference"). GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_declared_recipient_is_not_over_released_stdlib_4_8) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var hh := new H(i); "
        "      var d := new Dictionary<int, Fn>(); "
        "      d.Add(0, hh.cb); "
        "      var v: Fn? := null; "
        "      var ok := d.TryGetValue(0, out v); "
        "      t := t + v!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The declared recipient, the entry then removed.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_declared_recipient_survives_remove_stdlib_4_8) {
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
        "      var v: Fn? := null; "
        "      var ok := d.TryGetValue(0, out v); "
        "      var rm := d.Remove(0); "
        "      t := t + v!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The recipient already HOLDS a value: the write gives the displaced value
// back (a leak here would be the displaced closure), and the value written
// survives the table's `Clear()`.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_recipient_holding_a_value_gives_it_back_stdlib_4_8) {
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
        "      var v: Fn? := lambda() => 5; "
        "      var ok := d.TryGetValue(0, out v); "
        "      d.Clear(); "
        "      t := t + v!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// A MISS writes `null` (stdlib §4.8: "false path assigns null") over a
// recipient that holds a value: the displaced value is given back.
//
// RED on the base: LeakSanitizer (the displaced closure, once per
// iteration). GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_miss_gives_the_displaced_value_back_stdlib_4_8) {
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
        "      var v: Fn? := lambda() => 5; "
        "      var ok := d.TryGetValue(99, out v); "
        "      t := t + (if v = null then 1 else 0); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// The recipient is the enclosing method's own `out` parameter (§22.3): the
// caller's slot holds +1, so the write takes it.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_through_a_user_out_parameter_survives_clear_stdlib_4_8) {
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
        "  static method Pull(d: Dictionary<int, Fn>, out v: Fn?): bool "
        "    return d.TryGetValue(0, out v); "
        "  end Pull; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<int, Fn>(); Program.Fill(d, i); "
        "      var v: Fn? := null; "
        "      var ok := Program.Pull(d, out v); "
        "      d.Clear(); "
        "      t := t + v!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The recipient is the enclosing method's `ref` parameter.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_into_a_ref_parameter_survives_clear_stdlib_4_8) {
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
        "  static method Pull(d: Dictionary<int, Fn>, ref v: Fn?) "
        "    var ok := d.TryGetValue(0, out v); "
        "  end Pull; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<int, Fn>(); Program.Fill(d, i); "
        "      var v: Fn? := null; "
        "      Program.Pull(d, ref v); "
        "      d.Clear(); "
        "      t := t + v!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The recipient is a class FIELD.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_into_a_class_field_survives_clear_stdlib_4_8) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Box "
        "  public f: Fn?; "
        "  public constructor() this.f := null; end constructor; "
        "end Box; "
        "public class Program "
        "  static method Fill(d: Dictionary<int, Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(0, h.cb); "
        "  end Fill; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<int, Fn>(); Program.Fill(d, i); "
        "      var b := new Box(); "
        "      var ok := d.TryGetValue(0, out b.f); "
        "      d.Clear(); "
        "      t := t + b.f!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The recipient is a local a lambda captured (a capture cell).
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_into_a_captured_local_survives_clear_stdlib_4_8) {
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
        "      var v: Fn? := null; "
        "      var k := lambda() => v!(); "
        "      var ok := d.TryGetValue(0, out v); "
        "      d.Clear(); "
        "      t := t + k(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The inline recipient of a `while` CONDITION (§22.4): the condition is
// evaluated again inside the recipient's scope, so each evaluation gives
// back what the previous one left. The body removes the entry it just read.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_out_var_in_a_while_condition_stdlib_4_8) {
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
        "      d.Add(1, lambda() => i + 1000); "
        "      var n := 0; "
        "      while d.TryGetValue(n, out var g) do "
        "        var rm := d.Remove(n); "
        "        t := t + g!(); "
        "        n := n + 1; "
        "      end while; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "239800\n");
}

// The inline recipient is REASSIGNED: the store gives back the value it
// displaces, which the base's plain out write had never taken.
//
// RED on the base: the runtime's §28.9 over-release check. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_out_var_reassigned_is_not_over_released_stdlib_4_8) {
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
        "      var ok := d.TryGetValue(0, out var g); "
        "      g := lambda() => 2; "
        "      d.Clear(); "
        "      t := t + g!(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

// The STRING-keyed table (its own runtime entry point).
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_string_key_out_var_survives_clear_stdlib_4_8) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  static method Fill(d: Dictionary<string, Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(\"a\", h.cb); "
        "  end Fill; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<string, Fn>(); Program.Fill(d, i); "
        "      if d.TryGetValue(\"a\", out var g) then "
        "        d.Clear(); "
        "        t := t + g!(); "
        "      end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The SortedDictionary twin.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           sorted_dictionary_try_get_value_out_var_survives_clear_stdlib_4_17) {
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
        "      if d.TryGetValue(0, out var g) then "
        "        d.Clear(); "
        "        t := t + g!(); "
        "      end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// The table's value type is a bare type parameter, substituted by the
// function type.
//
// RED on the base: heap-use-after-free. GREEN with the fix.
BEZEL_TEST(fn_dict_try_get_value_out_takes_reference_10028,
           try_get_value_at_a_type_parameter_survives_clear_stdlib_4_8) {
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
        "  static method Gt<V>(d: Dictionary<int, V>, f: (V) -> int): int "
        "    var n := 0; "
        "    if d.TryGetValue(0, out var g) then d.Clear(); n := f(g!); end if; "
        "    return n; "
        "  end Gt; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var d := new Dictionary<int, Fn>(); Program.Fill(d, i); "
        "      t := t + Program.Gt<Fn>(d, lambda(f) => f()); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

}  // namespace
