// Regression tests for #10178, #11167, #10189 and #10221: the slots of an
// inline array of strings (`[N]string`, `[N]string?`, `[N]T` at `T := string`).
//
// THE RULE (#9543; spec §37.8 *Held while referenced*, §15.1, §41.1, v0.375).
// "A runtime-managed value is not reclaimed while any live location refers to
// it ... a slot ... of an inline array whose holder has not released it"
// (§37.8). This implementation counts references, so every slot holds one of
// its own: a value of such a type that leaves an expression carries one per
// slot, every store adopts it, a consumer that only reads gives it back at
// the end of the full expression (§37.6), a slot store releases what it
// displaces, and a local or a class instance releases its slots at its end
// (src/codegen/LlvmBackend_InlineArraySlots.cpp).
//
// THE DEFECTS. Before that rule a slot owned a reference only where a
// declaration literal met a local the escape walk admitted. Every other write
// took none (a slot store, an assigned literal, a field), so a later release
// of the source freed the slot's string, or the array's own release freed it
// twice; and what a store displaced was never released.
//
// Every row loops 200 times (or is the issue's own program) and is RED on the
// base (r30-c1 without this change): the header of each row states how.
#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// THE ORACLE: the program ran, printed exactly `out`, LSan counted zero leaked
// allocations, and there is no sanitizer report of any kind (a use-after-free
// or an over-release abort fails the row through `exitCode` / the report text).
void expectClean(const JitResult& r, const char* out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        diagnosticText(r), leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

}  // namespace

// #10178 repro 1. Base: 7290 B / 400 allocations leaked (the displaced "x{k}").
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           slot_store_releases_the_displaced_string_issue_repro_1_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      var v: [2]string := [$"x{k}", $"y{k}"];
      v[0] := $"z{k}";
      t := t + v[0].Length + v[1].Length;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// #10178 repro 2. Base: "refcount over-release (string)", exit 134.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           slot_to_slot_store_takes_its_own_reference_issue_repro_2_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      var v: [2]string := [$"x{k}", $"y{k}"];
      v[0] := v[1];
      t := t + v[0].Length + v[1].Length;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// #10178, comment of 2026-12-23 (first program). Base: an empty line, then a freed read.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           stored_local_then_reassigned_keeps_the_slot_issue_comment_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var k := 7;
    var s := $"ab{k}";
    var l: [1]string := [""];
    l[0] := s;
    s := $"zz{k}";
    Console.WriteLine(l[0]);
    return 0;
  end Main;
end Program;
)BZL"),
                "ab7\n");
}

// #10178, comment of 2026-12-23 (second program). Base: one line, then "refcount over-release (string)".
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           out_local_stored_into_two_slots_issue_comment_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class C
  static method Get(i: int, out x: string?): bool x := $"key{i}"; return true; end Get;
  static method Churn(i: int): int
    var t := $"zzz{i}";
    return t.Length;
  end Churn;
  public static method Work(i: int)
    var ia: [2]string := ["", ""];
    if Get(i, out var r) then
      ia[0] := r!;
      ia[1] := r!;
    end if;
    _ := Churn(i);
    Console.WriteLine($"{ia[0]} {ia[1]}");
  end Work;
end C;
public class Program
  public static method Main(): int
    C.Work(100);
    C.Work(101);
    return 0;
  end Main;
end Program;
)BZL"),
                "key100 key100\nkey101 key101\n");
}

// #11167's repro. Base: a freed string is read (SEGV under ASan).
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           whole_assignment_of_a_literal_takes_references_issue_11167_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;

public class Program
  public static method Main(): int
    var k := 7;
    var s := "ab" + k.ToString();
    var l: [1]string := [""];
    l := [s];
    s := "zz" + k.ToString();
    Console.WriteLine(l[0]);
    return 0;
  end Main;
end Program;
)BZL"),
                "ab7\n");
}

// #11167's table row "h.Xs := [s] on a field of a class", 200 times. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           field_assignment_of_a_literal_takes_references_issue_11167_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
public class H
  public Xs: [1]string := [""];
  public constructor() end constructor;
end H;
public class Program
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      var h := new H();
      var s := "ab" + k.ToString();
      h.Xs := [s];
      s := "zz" + k.ToString();
      t := t + h.Xs[0].Length + s.Length;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1780\n");
}

// #10189's two shapes left open by the R47 verification (a +1 local stored into a string? slot; a double overwrite). Base: 21870 B / 1200 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           nullable_slot_stores_of_a_local_and_a_double_overwrite_issue_10189_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      var v: [2]string? := [null, null];
      var s := $"s{k}";
      v[1] := s;
      v[0] := $"a{k}";
      v[0] := $"b{k}";
      t := t + (v[0]?.Length ?? 0) + (v[1]?.Length ?? 0);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// #10221's explicit-argument repro. Base: 7400 B / 400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           nullable_literal_argument_gives_its_strings_back_issue_10221_spec_37_6) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method AW(xs: [3]string?): int
    return xs.Length;
  end AW;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      n := n + AW(["ab" + "cd", null, "ef"]);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=600\n");
}

// rev-m105b p06: a getter returning a field's array, then a slot store into the copy. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           getter_result_then_slot_store_leaves_the_field_alone_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class H
  private _a: [2]string;
  public constructor(x: string, y: string) _a := [x, y]; end constructor;
  public method Get(): [2]string => _a;
  public method First(): string => _a[0];
end H;
public class Program
  static method Work(k: int): int
    var h := new H($"a{k}", $"b{k}");
    var b := h.Get();
    b[0] := $"c{k}";
    return b[0].Length + h.First().Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// rev-m105b p16's class: a [2]T field, a T slot store and a [2]T result at T = string. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           generic_array_field_and_slot_store_at_string_spec_14_1) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class G<T>
  public Xs: [2]T;
  public constructor(a: T, b: T) Xs := [a, b]; end constructor;
  public method Set(i: int, x: T) Xs[i] := x; end Set;
  public method Get(i: int): T => Xs[i];
  public method All(): [2]T => Xs;
end G;
public class Program
  static method Work(k: int): int
    var s: string := $"a{k}";
    var g := new G<string>(s, $"b{k}");
    g.Set(0, $"c{k}");
    g.Set(1, s);
    s := $"d{k}";
    var w := g.All();
    w[0] := $"e{k}";
    var x := g.Get(1);
    return x.Length + w[0].Length + w[1].Length + s.Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2760\n");
}

// A [2]string passed through Id<X>(x: X): X, then a slot store into the result. Base: 7290 B / 400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           generic_identity_of_a_whole_array_then_slot_store_spec_14_1) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Id<X>(x: X): X => x;
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var w := Id<[2]string>(v);
    w[0] := $"c{k}";
    return v[0].Length + w[0].Length + w[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// rev-m105b p22: an element of an Array<string> stored into a slot, then overwritten. Base: 7290 B / 400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           for_each_element_stored_into_a_slot_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(k: int): int
    var list := new Array<string>();
    list.Add($"a{k}");
    list.Add($"b{k}");
    var v: [2]string := [$"c{k}", $"d{k}"];
    for var e in list do
      v[0] := e;
    end for;
    v[0] := $"e{k}";
    var t := 0;
    for var e in list do
      t := t + e.Length;
    end for;
    return t + v[0].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// rev-m105b p23: a captured string stored into a slot inside a lambda, then overwritten. Base: 21870 B / 1200 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           captured_string_stored_into_a_slot_in_a_lambda_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(k: int): int
    var s := $"a{k}";
    var f := lambda(): int => do
      var v: [2]string := [$"c{k}", $"d{k}"];
      v[0] := s;
      v[0] := $"e{k}";
      return v[0].Length;
    end;
    return f() + s.Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// rev-m105 g_local_copy: a copy takes N references, a store into it releases only its own. Base: 7290 B / 400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           copy_then_slot_store_into_the_copy_spec_15_1) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var w := v;
    w[0] := $"c{k}";
    return v[0].Length + w[0].Length + w[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// w := v over a live w, then a store into v. Base: 36450 B / 2000 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           whole_assignment_of_a_copy_releases_the_displaced_slots_spec_15_1) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var w: [2]string := [$"c{k}", $"d{k}"];
    w := v;
    v[0] := $"e{k}";
    return v[0].Length + w[0].Length + w[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// rev-m105 h_param_minimal: the callee stores into its by-value parameter. Base: 21870 B / 1200 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           by_value_parameter_store_releases_only_the_callees_slot_spec_22_3) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Fill(v: [2]string, k: int): int
    v[0] := $"c{k}";
    return v[0].Length;
  end Fill;
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var n := Fill(v, k);
    return n + v[0].Length + v[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// A slot store into a class field's array, from a fresh string and from a local that is then reassigned. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           field_slot_store_takes_and_releases_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class H
  public Xs: [2]string;
  public constructor(a: string, b: string) Xs := [a, b]; end constructor;
end H;
public class Program
  static method Work(k: int): int
    var h := new H($"a{k}", $"b{k}");
    h.Xs[0] := $"c{k}";
    var s: string := $"d{k}";
    h.Xs[1] := s;
    s := $"e{k}";
    return h.Xs[0].Length + h.Xs[1].Length + s.Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// A field's array passed to a method that overwrites the field's slots and then reads its parameter. Base: 36450 B / 2000 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           field_lent_to_a_callee_that_overwrites_it_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class H
  public Xs: [2]string := ["", ""];
  public constructor() end constructor;
  public method UseAndReset(v: [2]string, k: int): int
    Xs[0] := $"c{k}";
    Xs := [$"d{k}", $"e{k}"];
    return v[0].Length + v[1].Length;
  end UseAndReset;
end H;
public class Program
  static method Work(k: int): int
    var h := new H();
    h.Xs := [$"a{k}", $"b{k}"];
    return h.UseAndReset(h.Xs, k) + h.Xs[0].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// §15.1.2: the iteration variable "is a copy of the slot's value". Base: 43740 B / 2400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           for_each_over_a_local_whose_slots_the_body_overwrites_spec_15_1_2) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var t := 0;
    for var e in v do
      v[0] := $"c{k}";
      v[1] := $"d{k}";
      t := t + e.Length;
    end for;
    return t;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// §41.1 indexer-get: "reference out". Base: 7290 B / 400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           slot_read_into_a_local_then_the_slot_is_overwritten_spec_41_1) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var x := v[0];
    v[0] := $"c{k}";
    return x.Length + v[0].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// A local built from a literal, stored into, then returned. Base: 7290 B / 400 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           returned_local_after_a_slot_store_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    var v: [2]string := [$"a{k}", $"b{k}"];
    v[1] := $"c{k}";
    return v;
  end Mk;
  static method Work(k: int): int
    var v := Mk(k);
    return v[0].Length + v[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// Consumer that does not store: `_ := Mk(k);`. Base: 14580 B / 800 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           discarded_call_result_gives_its_strings_back_spec_17_13) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  static method Work(k: int): int
    _ := Mk(k);
    return k;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "19900\n");
}

// Consumer that does not store: `Mk(k)[0].Length`. Base: 14580 B / 800 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           indexed_call_result_gives_its_strings_back_spec_37_6) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  static method Work(k: int): int
    return Mk(k)[0].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "690\n");
}

// Consumer that does not store: `Mk(k) = Mk(k)`. Base: 29160 B / 1600 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           compared_call_results_give_their_strings_back_spec_15_1_2) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  static method Work(k: int): int
    if Mk(k) = Mk(k) then return 1; end if;
    return 0;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "200\n");
}

// Consumer that does not store: `for var e in Mk(k)`, left by `break`. Base: 14580 B / 800 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           for_each_over_a_call_result_with_break_spec_37_6) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  static method Work(k: int): int
    var t := 0;
    for var e in Mk(k) do
      t := t + e.Length;
      if t > 0 then break; end if;
    end for;
    return t;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "690\n");
}

// Consumer that does not store: `Sum(Mk(k))`. Base: 14580 B / 800 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           call_result_as_a_by_value_argument_spec_37_6) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  static method Sum(v: [2]string): int => v[0].Length + v[1].Length;
  static method Work(k: int): int
    return Sum(Mk(k));
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1380\n");
}

// `(if c then v else Mk(k))` bound, then stored into. Base: 29124 B / 1604 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           conditional_of_a_local_and_a_call_result_spec_37_8) {
    expectClean(runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"b{k}"];
    var w := (if k > 100 then v else Mk(k));
    w[0] := $"c{k}";
    return v[0].Length + w[0].Length + w[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2070\n");
}

// A slot read of a call result that is a whole full expression: the read
// takes its reference before the temporary array gives its own back (§37.6).
// Base: 29560 B / 1600 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           discarded_slot_of_a_call_result_spec_37_6) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"bb{k}"];
  end Mk;
  static method Id(v: [2]string): [2]string => v;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      _ := Mk(k)[0];
      _ := Id(Mk(k))[1];
      t := t + 1;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "200\n");
}

// A method that returns a user record whose NAME contains "Task" runs to
// completion inside the call: it reads its argument like any other method.
// Base: 14780 B / 800 allocations leaked.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           argument_of_a_method_returning_a_user_type_named_like_a_task_spec_37_6) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
record TaskInfo(N: int);
public class Program
  static method Mk(k: int): [2]string
    return [$"a{k}", $"bb{k}"];
  end Mk;
  static method Measure(a: [2]string): TaskInfo => new TaskInfo(a[0].Length + a[1].Length);
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Measure(Mk(k)).N;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "1580\n");
}

// A property read through the abstract declaration (§12.5): the accessor that
// runs is the one the compiler makes for the overriding auto-property, which
// copies the slots out and takes nothing, so the read takes the references.
// Base: 14780 B / 800 allocations leaked. Red too (an over-release) when a
// property that is not an auto-property counts as a written accessor.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           abstract_property_read_from_an_auto_property_override_spec_12_5) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public abstract class Ab
  public abstract property Q: [2]string;
end Ab;
public class Ac: Ab
  public override property Q: [2]string := ["a", "b"];
end Ac;
public class Program
  static method Sum(v: [2]string): int => v[0].Length + v[1].Length;
  static method Mk(k: int): [2]string
    return [$"a{k}", $"bb{k}"];
  end Mk;
  static method Work(k: int): int
    using var c := new Ac();
    var i: Ab := c;
    c.Q := Mk(k);
    var x := i.Q;
    var y := i.Q;
    return Sum(x) + Sum(y) + Sum(c.Q);
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "4740\n");
}

// The write twin: the setter that runs stores the value and takes nothing, so
// the store gives it references of its own and the local keeps its own.
// Base: 14780 B / 800 allocations leaked. Red too (an over-release) when the
// setter is lent the local.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           abstract_property_write_to_an_auto_property_override_spec_12_5) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public abstract class Ab
  public abstract property Q: [2]string;
end Ab;
public class Ac: Ab
  public override property Q: [2]string := ["a", "b"];
end Ac;
public class Program
  static method Sum(v: [2]string): int => v[0].Length + v[1].Length;
  static method Work(k: int): int
    var v: [2]string := [$"a{k}", $"bb{k}"];
    using var c := new Ac();
    var i: Ab := c;
    i.Q := v;
    return Sum(c.Q) + Sum(v);
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "3160\n");
}

// The same for an interface's property, which is always called through a slot
// (§11.2), here in its block form (§23.3) and implemented by an auto-property:
// its declaration has an accessor list, so it does not look like an
// auto-property, and none of `virtual`, `override` or `abstract`.
// Base: 800 allocations leaked. Red too (an over-release) when the modifiers
// alone decide that a property is called through a slot.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           interface_block_property_read_from_an_auto_property_spec_11_2) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public interface IQ
  property Q: [2]string get; set; end Q;
end IQ;
public class Cq: IQ
  public property Q: [2]string := ["a", "b"];
end Cq;
public class Program
  static method Sum(v: [2]string): int => v[0].Length + v[1].Length;
  static method Mk(k: int): [2]string
    return [$"a{k}", $"bb{k}"];
  end Mk;
  static method Work(k: int): int
    using var c := new Cq();
    var i: IQ := c;
    c.Q := Mk(k);
    var x := i.Q;
    var y := i.Q;
    return Sum(x) + Sum(y) + Sum(c.Q);
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "4740\n");
}

// A static auto-property (§23.1) is storage as well, and its read copies the
// slots: the local takes references of its own.
// Base: 7290 B / 400 allocations leaked. Red too (a use-after-free) when a
// static property counts as a written accessor.
BEZEL_TEST(inline_array_string_slot_ownership_10178,
           static_auto_property_read_and_copy_stored_to_spec_23_1) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
public class Sp
  public static readonly property R: [2]string := Program.Mk(7);
end Sp;
public class Program
  static method Sum(v: [2]string): int => v[0].Length + v[1].Length;
  public static method Mk(k: int): [2]string
    return [$"a{k}", $"bb{k}"];
  end Mk;
  static method Work(k: int): int
    var x := Sp.R;
    var y := Sp.R;
    x[0] := $"s{k}";
    return Sum(x) + Sum(y) + Sp.R[1].Length;
  end Work;
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      t := t + Work(k);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"),
                "2890\n");
}
