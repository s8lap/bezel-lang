// Regression tests for #9542 — INVOKING a §27.6 bound method reference over a
// value-shaped receiver LOCAL or PARAMETER handed back (or left behind) an
// UNOWNED alias of the captured payload.
//
// THE DEFECT (MEASURED on r30-c1 @ 48c1b554c, `--sanitize=address`).
//
// §27.6 (v0.360) binds a method reference over a value-shaped receiver "by
// copy", and since #9442 the capture cell takes its own +1 on the receiver's
// runtime-managed payload (§28.9) and its env disposer drops it. That made
// the reference's FORMATION a disciplined alias, and the two escape analyses
// that decide whether the receiver's own scope-end release stays armed —
// `StringEscapeWalker` (the caller's record local) and
// `ValueParamEscapeWalker` (a by-value parameter) — admitted `n.M` / `p.M` as
// a SAFE read in any value position. But INVOKING the reference is a second
// channel: it runs `M` with `this` bound to the CAPTURED copy (§9 "Value
// receivers are borrows"), whose payload IS the receiver's. A method that
// returns its receiver (`Dup(): N => this`) or a record-typed field of it
// hands the invoker a RAW copy of that payload, and a method that stores
// `this` into a longer-lived object (`h._n := this`) leaves one behind. Kept
// past the capture cell and the receiver, that copy is read after both
// releases freed it: a heap-use-after-free in `main`.
//
// THE FIX. Both analyses admit the reference only when invoking it can do
// neither (`Emitter::isValueShapedMRefInvocationDisciplined`): its RESULT is
// unit, a scalar or a non-null `string` (the ONE test,
// `valueShapedMRefResultCarriesNoAlias`, shared with #9492's receiver mode
// and #9612's lambda rule), and the named method's BODY is
// receiver-non-escaping under the receiver-mode walk. Otherwise the
// reference is an ESCAPE of its receiver — the leak direction the CALL
// spelling (`keep := n.Dup()`, the #1747 receiver-taint) already takes.
//
// ORACLE: `runAotChecked` (AddressSanitizer over the generated module). Each
// row LOOPS 200 times with a fresh `string` payload per iteration and asserts
// the program's own output and the absence of any use-after-free /
// double-free report. A leak is NOT asserted absent on the red rows: their
// fixed verdict is the CALL spelling's leak (record locals are not released
// once reassigned, #9470). The two named controls at the end assert NO leak.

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

// LeakSanitizer's byte count (0 when it printed no summary); prints it.
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

// Memory SAFETY: the whole output, no AddressSanitizer report, and at most
// `maxLeakBytes` leaked (#9952).
void expectNoUseOfFreedPayload(const JitResult& r, const std::string& out,
                               unsigned long long maxLeakBytes) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// The controls: memory safety, a clean exit, and NO leak.
void expectClean(const JitResult& r, const std::string& out) {
    expectNoUseOfFreedPayload(r, out, 0ull);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---- local_receiver_dup_result_kept_in_outer_local_spec_27_6_28_9
//
// The issue's repro: `var g: () -> N := n.Dup; keep := g();` inside an inner
// `do` block, `keep` read after the block. `Dup(): N => this` hands back a
// raw copy of the CAPTURED receiver, whose payload is `n`'s.
//
// RED on the base: "heap-use-after-free ... in main", no output.
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           local_receiver_dup_result_kept_in_outer_local_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        var g: () -> N := n.Dup;\n"
        "        keep := g();\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- local_receiver_dup_result_kept_in_a_field_spec_27_6_28_9
//
// The result of invoking the reference over a LOCAL is stored into a class
// field (`h._n := g();`) and read after the receiver's block.
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           local_receiver_dup_result_kept_in_a_field_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public class Holder\n"
        "  public _n: N? := null;\n"
        "end Holder;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        var g: () -> N := n.Dup;\n"
        "        h._n := g();\n"
        "      end;\n"
        "      total := total + h._n!.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- local_receiver_dup_result_kept_in_a_collection_spec_27_6_28_9
//
// The result of invoking the reference over a LOCAL is kept in a COLLECTION
// built from a literal (`xs := [g()];`) and read after the receiver's block.
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           local_receiver_dup_result_kept_in_a_collection_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var xs := new Array<N>();\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        var g: () -> N := n.Dup;\n"
        "        xs := [g()];\n"
        "      end;\n"
        "      total := total + xs[0].Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- local_receiver_dup_result_returned_spec_27_6_28_9
//
// The result of invoking the reference over a LOCAL is RETURNED from the
// method that owns the local (`return g();`) and read by the caller.
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           local_receiver_dup_result_returned_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  static method Make(i: int): N\n"
        "    var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "    var g: () -> N := n.Dup;\n"
        "    return g();\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := Make(i);\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- local_receiver_unit_method_storing_this_spec_27_6_28_9
//
// A UNIT-result method that stores `this` (`Stash(h): () => h._n := this`),
// referenced over a LOCAL and invoked (`g(h)`): the result channel is clean,
// the BODY channel leaves a raw copy of the captured payload behind (the
// r43-rev-c102-9492-ff2 review's s1e probe, the issue's comment).
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           local_receiver_unit_method_storing_this_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public _n: N? := null;\n"
        "  public _g: (() -> N)? := null;\n"
        "  public _s: (() -> string)? := null;\n"
        "  public _u: (() -> ())? := null;\n"
        "end Holder;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method Desc(): string => Name;\n"
        "  public method Stash(h: Holder): ()\n"
        "    h._n := this;\n"
        "  end Stash;\n"
        "  public method Outer(): (Holder) -> () => Stash;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        var g: (Holder) -> () := n.Stash;\n"
        "        g(h);\n"
        "      end;\n"
        "      total := total + h._n!.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- local_receiver_record_field_result_kept_spec_27_6_28_9
//
// A method returning a RECORD-typed field of its receiver (`GetInner(): R =>
// Inner`), referenced over a LOCAL; the returned `R` shares the captured
// payload's `Label` string.
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           local_receiver_record_field_result_kept_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record R(Label: string)\n"
        "end R;\n"
        "public record N(Name: string, Inner: R)\n"
        "  public method GetInner(): R => Inner;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new R(\"z\");\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), new R(\"q\" + (i + 1000).ToString()));\n"
        "        var g: () -> R := n.GetInner;\n"
        "        keep := g();\n"
        "      end;\n"
        "      total := total + keep.Label.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 15200ull);
}

// ---- generic_record_local_receiver_record_field_result_kept_spec_27_6_28_9
//
// The record-field row over a GENERIC record receiver (`Box<int>`).
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           generic_record_local_receiver_record_field_result_kept_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record R(Label: string)\n"
        "end R;\n"
        "public record Box<T>(Value: T, Inner: R)\n"
        "  public method GetInner(): R => Inner;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new R(\"z\");\n"
        "      do\n"
        "        var n := new Box<int>(i, new R(\"q\" + (i + 1000).ToString()));\n"
        "        var g: () -> R := n.GetInner;\n"
        "        keep := g();\n"
        "      end;\n"
        "      total := total + keep.Label.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- param_receiver_dup_bound_then_invoked_and_returned_spec_27_6_28_9
//
// The issue's first PARAMETER twin: `var f: () -> N := p.Dup; return f();`,
// the caller keeping the result past its own local's block (the #9442
// `ValueParamEscapeWalker` admitted `p.Dup` in any value position, so the
// caller's release of `n` stayed armed).
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           param_receiver_dup_bound_then_invoked_and_returned_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  static method Outer(p: N): N\n"
        "    var f: () -> N := p.Dup;\n"
        "    return f();\n"
        "  end Outer;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        keep := Outer(n);\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- param_receiver_dup_passed_to_an_invoker_spec_27_6_28_9
//
// The issue's second PARAMETER twin: `Outer(p: N): N => Apply(p.Dup);` with
// `Apply(h: () -> N): N => h();`.
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           param_receiver_dup_passed_to_an_invoker_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  static method Apply(h: () -> N): N => h();\n"
        "  static method Outer(p: N): N => Apply(p.Dup);\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new N(\"z\", 1);\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        keep := Outer(n);\n"
        "      end;\n"
        "      total := total + keep.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- param_receiver_dup_result_stored_into_a_field_spec_27_6_28_9
//
// A PARAMETER receiver whose invoked reference's result is stored into a
// field the caller reads afterwards (`h._n := f();`).
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           param_receiver_dup_result_stored_into_a_field_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public class Holder\n"
        "  public _n: N? := null;\n"
        "end Holder;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  static method Put(p: N, h: Holder)\n"
        "    var f: () -> N := p.Dup;\n"
        "    h._n := f();\n"
        "  end Put;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var h := new Holder();\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        Put(n, h);\n"
        "      end;\n"
        "      total := total + h._n!.Name.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- param_receiver_record_field_result_returned_spec_27_6_28_9
//
// The record-field row over a PARAMETER receiver (`var f: () -> R :=
// p.GetInner; return f();`).
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           param_receiver_record_field_result_returned_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record R(Label: string)\n"
        "end R;\n"
        "public record N(Name: string, Inner: R)\n"
        "  public method GetInner(): R => Inner;\n"
        "end N;\n"
        "public class Program\n"
        "  static method Outer(p: N): R\n"
        "    var f: () -> R := p.GetInner;\n"
        "    return f();\n"
        "  end Outer;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new R(\"z\");\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), new R(\"q\" + (i + 1000).ToString()));\n"
        "        keep := Outer(n);\n"
        "      end;\n"
        "      total := total + keep.Label.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 15200ull);
}

// ---- generic_record_param_receiver_record_field_result_returned_spec_27_6_28_9
//
// The record-field PARAMETER row over a GENERIC record (`Box<int>`).
//
// RED on the base: "heap-use-after-free ... in main".
// GREEN with the fix: the reference is an ESCAPE of its receiver, so the
// receiver's payload stays alive (the leak direction, never a UAF). The
// total is 200 x 5 = 1000.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           generic_record_param_receiver_record_field_result_returned_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record R(Label: string)\n"
        "end R;\n"
        "public record Box<T>(Value: T, Inner: R)\n"
        "  public method GetInner(): R => Inner;\n"
        "end Box;\n"
        "public class Program\n"
        "  static method Outer(p: Box<int>): R\n"
        "    var f: () -> R := p.GetInner;\n"
        "    return f();\n"
        "  end Outer;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := new R(\"z\");\n"
        "      do\n"
        "        var n := new Box<int>(i, new R(\"q\" + (i + 1000).ToString()));\n"
        "        keep := Outer(n);\n"
        "      end;\n"
        "      total := total + keep.Label.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectNoUseOfFreedPayload(runAotChecked(source), "1000\n", 7600ull);
}

// ---- CONTROL 1 (base-green): a STRING-field result over a LOCAL ------------
//
// `GetName(): string => Name`, referenced over a LOCAL, invoked, and the
// result kept past the receiver. The method's `return` mints +1 (#429 /
// #2196), so the result is a reference of its own and the reference must stay
// ADMITTED: the local's release stays armed and nothing leaks.
//
// GREEN on the base and with the fix. It pins that the fix keeps admitting a
// string-result reference: a fix that read the returned storage `Name` as an
// escape would withhold the release and leak (as the CALL spelling does).
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           control_local_receiver_string_field_result_stays_admitted_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := \"z\";\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        var g: () -> string := n.GetName;\n"
        "        keep := g();\n"
        "      end;\n"
        "      total := total + keep.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), "1000\n");
}

// ---- CONTROL 2 (base-green): the same over a PARAMETER ---------------------
//
// `var f: () -> string := p.GetName; return f();` — the parameter mode's
// twin of control 1, pinning the same admission in the parameter mode.
BEZEL_TEST(bound_method_ref_invoked_alias_9542,
           control_param_receiver_string_field_result_stays_admitted_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "import System.Collections;\n"
        "public record N(Name: string, Age: int)\n"
        "  public method Dup(): N => this;\n"
        "  public method GetName(): string => Name;\n"
        "end N;\n"
        "public class Program\n"
        "  static method Outer(p: N): string\n"
        "    var f: () -> string := p.GetName;\n"
        "    return f();\n"
        "  end Outer;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var keep := \"z\";\n"
        "      do\n"
        "        var n := new N(\"p\" + (i + 1000).ToString(), 30);\n"
        "        keep := Outer(n);\n"
        "      end;\n"
        "      total := total + keep.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), "1000\n");
}
