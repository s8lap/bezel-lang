// Regression tests for #10481: a `[N]string` / `[N]string?` factory whose
// result holds its PARAMETER, called with a temporary, was a heap-use-after-
// free; the fixes tried before this one leaked somewhere else instead.
//
// THE DEFECT. The callee stored its parameter into the result slot bare, and
// the caller decided separately — from the callee's declared types, for the
// whole call — whether to withhold the release of a NAMED local argument
// (calleeReturnMayAliasStringArgUnretained). A TEMPORARY argument was released
// right after the call, so the slot dangled. The two refuted cuts
// (bde0b99bb; c09e49db7 + f05acf2df) each taught one side new source
// spellings, and the callee's +1 and the caller's withhold then disagreed on
// the spellings the other side had not been taught.
//
// THE FIX is one decision both sides read off the DECLARED return type
// (inlineArrayOfStringResultType): in a callable declared to return a
// non-owning inline array of `string` / `string?`, every result slot that IS
// one of its by-value string parameters holds a reference of its own. The
// callee decides that by pointer identity at each `return`, not by spelling;
// the caller therefore releases a string argument like any other (a named
// local at scope end, a temporary after the call) and releases the result's
// slots as before. A result nothing owns is settled where it provably ends:
// a discarded one after the call, one read in place at the end of its full
// expression (§28.3.11), and one bound to a local that never escapes holds
// the reference of a slot that is the enclosing callable's own argument
// until the local's scope ends (not just until the call returns: a closure
// the body invokes may reassign the caller's variable, rows 15 and 16).
//
// Every numbered row is RED on r30-c1 and green with the fix. The two CONTROL
// rows are green on the base; each is red under a plausible wrong fix, named
// in its comment. The base-green shapes of the two refutation reviews are
// conformance corpus candidates, not rows here.
//
// Spec: §28.9 (runtime-managed types: a `string`'s lifetime is the runtime's,
// with no user involvement), §15.1 (inline arrays are values), §14.1 (an
// instantiation is the constructed declaration), v0.361. Every row is looped
// 200x (a one-shot leak is invisible to LSan).

#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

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

// 1 -- THE ISSUE'S OWN REPRO: a `[2]string?` factory returning a literal
// over its parameter, called with a temporary. Base: heap-use-after-free (the
// temporary is released after the call and `v[0]` still points at it).
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           the_issues_own_repro_temporary_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Mk(s: string): [2]string?
    return [s, null];
  end Mk;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v := Mk($"s{k}");
      n := n + (v[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=690\n");
}

// 2 -- the `[2]string` twin. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           non_nullable_literal_temporary_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v := F.Mk($"s{k}");
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 3 -- the parameter reaches the result through a SLOT STORE into a
// returned local, not a literal: the spelling the first refuted cut's
// callee-side enumeration and caller-side predicate disagreed on. Base:
// heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           slot_store_into_returned_local_temporary_argument_spec_15_1) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    var a: [2]string := ["x", "y"];
    a[1] := s;
    return a;
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v := F.Mk($"s{k}");
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 4 -- a VIRTUAL callee: the caller cannot read the body that runs, so
// the decision is the declared return type alone. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           virtual_override_temporary_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class B
  public constructor()
  end constructor;
  public virtual method Mk(s: string): [2]string => ["b", s];
end B;
public class D : B
  public constructor()
  end constructor;
  public override method Mk(s: string): [2]string
    var a: [2]string := ["d", "d"];
    a[1] := s;
    return a;
  end Mk;
end D;
public class Program
  public static method Main(): int
    var n := 0;
    var o: B := new D();
    for var k in 0..<200 do
      var v := o.Mk($"s{k}");
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 5 -- a factory that forwards its parameter to another factory: the
// inner callee already gave the slot its reference, and the outer one must
// not add a second. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           nested_factory_call_temporary_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk0(s: string): [2]string
    return [s, "q"];
  end Mk0;
  public static method Mk(s: string): [2]string
    return F.Mk0(s);
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v := F.Mk($"s{k}");
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 6 -- a FUNCTION VALUE of type `(string) -> [2]string`: the lambda is
// armed on the same signature its caller reads. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           lambda_function_value_temporary_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    var f: (string) -> [2]string := lambda(x: string) => [x, "q"];
    for var k in 0..<200 do
      var v := f($"s{k}");
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 7 -- a DISCARDED result over a named local. Base: the caller withheld
// the local's release for a result nobody releases — one string leaked per
// iteration (7290 B / 400 allocations).
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           discarded_result_named_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var s := $"s{k}";
      F.Mk(s);
      n := n + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=690\n");
}

// 8 -- a generic method DECLARED `[2]string`, reached through a method
// reference: its specialisation is armed for the `string` formal. Base:
// heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           generic_method_reference_temporary_argument_spec_14_1) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk<T>(s: string, x: T): [2]string
    return [s, "q"];
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    var f: (string, int) -> [2]string := F.Mk<int>;
    for var k in 0..<200 do
      var v := f($"s{k}", k);
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 9 -- `[2]T` in a method of `Box<T>` at `T := string`: the method is
// not generic itself, so it is armed on its INSTANTIATED signature, and a
// declaration literal over `T` takes no reference of its own. Base:
// heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           generic_class_type_parameter_result_temporary_argument_spec_14_1) {
    expectClean(runAotChecked(R"BZL(
module M;
public class Box<T>
  public X: int;
  public constructor()
    X := 1;
  end constructor;
  public method Mk(x: T, d: T): [2]T
    var a: [2]T := [x, d];
    return a;
  end Mk;
end Box;
public class Program
  public static method Main(): int
    var n := 0;
    var bx := new Box<string>();
    for var k in 0..<200 do
      var v := bx.Mk($"s{k}", "dd");
      n := n + v[0].Length + v[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1090\n");
}

// 10 -- a `[2]string?` result #10221 does not admit (not a literal
// factory), named local argument, two calls over the same local. Base: the
// local's release is withheld and the result's slots are never released —
// one string leaked per iteration.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           nullable_hand_filled_named_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string?
    var a: [2]string? := [null, null];
    a[0] := s;
    return a;
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var s := $"s{k}";
      var v := F.Mk(s);
      var w := F.Mk(s);
      n := n + (v[0]?.Length ?? 0) + (w[0]?.Length ?? 0) + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=2070\n");
}

// 11 -- a returned local that is a WHOLE-ARRAY COPY of another local: the
// copy assignment already retained each slot. Base: with a NAMED argument
// the caller withholds its release on top of the copy's reference, one
// string leaked per iteration (the temporary-argument call is clean on the
// base). The second refuted cut (c09e49db7) leaked the temporary-argument
// call instead: it retained the copy's slots a second time at the return
// (its review's a07).
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           whole_array_copy_is_not_retained_twice_named_and_temporary_arguments_spec_15_1) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    var a: [2]string := [s, "q"];
    var b: [2]string := ["x", "y"];
    b := a;
    return b;
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var s := $"s{k}";
      var v := F.Mk(s);
      n := n + v[0].Length + v[1].Length + s.Length;
      var w := F.Mk($"t{k}");
      n := n + w[0].Length + w[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=2470\n");
}

// 12 -- an UNBOUND result read in place: nothing binds it, so its reference
// is dropped at the end of the full expression (§28.3.11). Base:
// heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           unbound_result_read_in_place_temporary_argument_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      n := n + F.Mk($"t{k}")[0].Length + F.Mk($"u{k}")[0].Substring(1).Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1180\n");
}

// 13 -- an UNBOUND result passed to a formal its callee only reads. Base:
// heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           unbound_result_at_a_read_only_formal_temporary_argument_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
  public static method Len(a: [2]string): int
    return a[0].Length + a[1].Length;
  end Len;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      n := n + F.Len(F.Mk($"t{k}"));
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 14 -- a local in a LAMBDA body bound from a factory whose result OWNS its
// slot (the declaration shape), over the lambda's own parameter. Nothing
// releases a lambda body's inline-array locals, so the reference of the slot
// that is the lambda's own argument is held for the local and released when
// its scope ends. Base: one string leaked per iteration.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           lambda_body_local_over_its_own_parameter_spec_28_3) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method MkD(s: string): [2]string
    var a: [2]string := [s, "q"];
    return a;
  end MkD;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string) -> int := lambda(q: string) => do var v := F.MkD(q); return v[0].Length + v[1].Length; end;
    for var k in 0..<200 do
      n := n + g($"t{k}");
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// 15 -- a local nothing else releases (a lambda block's, and a method's
// that the body then keeps reading) bound over the callable's OWN parameter,
// read AFTER a closure the body invokes has overwritten the caller's holder
// of that argument. The local's slot must hold a reference of its own until
// the local dies. Base: two releases for one reference. Red under a caller
// half that gives the slot's reference back right after the call on the
// ground that "the caller keeps its argument alive for the whole call"
// (heap-use-after-free at the read).
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           local_over_own_parameter_outlives_the_callers_holder_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
  public static method MkD(s: string): [2]string
    var a: [2]string := [s, "q"];
    return a;
  end MkD;
end F;
public class G
  public static method Go(p: string, f: () -> int): int
    var v := F.Mk(p);
    var w := F.MkD(p);
    var z := f();
    return z + v[0].Length + w[0].Length;
  end Go;
end G;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int) -> int := lambda(p: string, f: () -> int) => do
      var v := F.Mk(p);
      var w := F.MkD(p);
      var z := f();
      return z + v[0].Length + w[0].Length;
    end;
    for var k in 0..<200 do
      var s := $"t{k}";
      var kill: () -> int := lambda() => do s := "new"; return 0; end;
      n := n + g(s, kill);
      var s2 := $"u{k}";
      var kill2: () -> int := lambda() => do s2 := "new"; return 0; end;
      n := n + G.Go(s2, kill2);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=2760\n");
}

// 16 -- the same local REASSIGNED from such a call in a loop: each
// assignment releases what the displaced value held and holds the new
// value's. Base: three strings leaked per call.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           reassigned_local_over_own_parameter_releases_the_displaced_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
  public static method MkD(s: string): [2]string
    var a: [2]string := [s, "q"];
    return a;
  end MkD;
end F;
public class G
  public static method Go(p: string, f: () -> int): int
    var v := F.Mk(p);
    for var j in 0..<3 do
      v := F.MkD(p);
    end;
    var z := f();
    return z + v[0].Length + v[1].Length;
  end Go;
end G;
public class Program
  public static method Main(): int
    var n := 0;
    var g: (string, () -> int) -> int := lambda(p: string, f: () -> int) => do
      var v := F.Mk(p);
      for var j in 0..<3 do
        v := F.MkD(p);
      end;
      var z := f();
      return z + v[0].Length + v[1].Length;
    end;
    for var k in 0..<200 do
      var s := $"t{k}";
      var kill: () -> int := lambda() => do s := "new"; return 0; end;
      n := n + g(s, kill);
      var s2 := $"u{k}";
      var kill2: () -> int := lambda() => do s2 := "new"; return 0; end;
      n := n + G.Go(s2, kill2);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=1780\n");
}

// 17 -- the same contract through a `const` local (§21.1), on both sides: a
// callee that returns one (bound to a literal over its parameter, or to
// another factory's result) and a caller that binds the result to one. Base:
// heap-use-after-free (`MkN`'s result over a temporary). A cut whose
// returned-local analysis knows only `var` declarations retains the slot of
// `MkC`'s `const` a second time and leaks one string per call (measured on
// this lane's own previous tip).
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           const_local_callee_and_caller_spec_21_1_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk0(s: string): [2]string
    return [s, "q"];
  end Mk0;
  public static method MkC(s: string): [2]string
    const a: [2]string := [s, "q"];
    return a;
  end MkC;
  public static method MkN(s: string): [2]string
    const a := F.Mk0(s);
    return a;
  end MkN;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      const v := F.MkC($"t{k}");
      n := n + v[0].Length + v[1].Length;
      const w := F.MkN($"u{k}");
      n := n + w[0].Length + w[1].Length;
      var s := $"v{k}";
      const x := F.MkN(s);
      n := n + x[0].Length + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=3160\n");
}

// CONTROL 1/2 (green on the base) -- a local bound over the method's own
// parameter and then RETURNED: the slot leaves with the result, so it keeps
// its reference. Red under a give-back that asks only whether the argument
// is lent and not whether the local escapes (heap-use-after-free in `Main`).
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           control_returned_local_over_a_parameter_keeps_its_reference_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method MkD(s: string): [2]string
    var a: [2]string := [s, "q"];
    return a;
  end MkD;
end F;
public class G
  public static method Go(p: string): [2]string
    var v := F.MkD(p);
    return v;
  end Go;
end G;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var r := G.Go($"t{k}");
      n := n + r[0].Length + r[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=890\n");
}

// CONTROL 2/2 (green on the base) -- a DISCARDED result over a temporary.
// Red under a fix that gives the slot a reference in the callee and leaves a
// discarded result unreleased (this lane's own first cut): one string leaked
// per iteration.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           control_discarded_result_temporary_argument_spec_28_9) {
    expectClean(runAotChecked(R"BZL(
module M;
public class F
  public static method Mk(s: string): [2]string
    return [s, "q"];
  end Mk;
end F;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      F.Mk($"s{k}");
      n := n + 1;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                "n=200\n");
}

// CROSS-MODULE -- the callee is an IMPORTED method: the caller has only its
// declared signature, which is all the decision reads. A named local used by
// two calls and a temporary, over a hand-filled `[2]string` and a `[2]string?`
// literal. Base: heap-use-after-free.
BEZEL_TEST(inline_array_string_result_identity_contract_10481,
           imported_factories_named_and_temporary_arguments_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back(ModuleSource{"Lib", R"BZL(
module Lib;
public class Maker
  public static method Hand(s: string): [2]string
    var a: [2]string := ["x", "y"];
    a[1] := s;
    return a;
  end Hand;
  public static method NLit(s: string): [2]string? => [s, null];
end Maker;
)BZL"});
    mods.push_back(ModuleSource{"M", R"BZL(
module M;
import Lib;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var s := $"s{k}";
      var v := Lib.Maker.Hand(s);
      var v2 := Lib.Maker.NLit(s);
      n := n + v[1].Length + (v2[0]?.Length ?? 0) + s.Length;
      var w := Lib.Maker.Hand($"t{k}");
      var w2 := Lib.Maker.NLit($"u{k}");
      n := n + w[1].Length + (w2[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"});
    expectClean(runAotModulesChecked(std::move(mods), "M"), "n=3450\n");
}
