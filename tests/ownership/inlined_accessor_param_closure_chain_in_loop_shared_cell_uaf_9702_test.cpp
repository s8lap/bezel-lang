// Regression test for issue #9702 — the INLINED-ACCESSOR twin of #9659.
// A by-value parameter of an accessor whose body the backend INLINES at the
// access site (an indexer setter's index parameter, a setter's implicit
// `value`), written inside a loop of the setter body and captured there by a
// closure CHAIN (`f := lambda() => prev() + s.Length`), was boxed into a
// per-iteration SNAPSHOT cell, so a closure kept alive past its iteration read
// a string the next pass's write had released: a heap-use-after-free.
//
// THE RULE. §27.5 (v0.360): "Modifications to a captured variable inside the
// lambda are visible outside, and vice versa." Only a `for` variable and a
// local declared inside a loop body get a fresh binding per iteration. §23.4:
// "An indexer is a property whose name is replaced by `[parameters]`", and
// §23.3: "The implicit setter parameter is `value`. It is a parameter of the
// setter" — so each is ONE variable for the accessor's activation, and a NEW
// variable for every invocation. §28.9: no read of a released object.
//
// THE DEFECT. Every inlined accessor binding marks its slot fresh per
// invocation (`loopBodyDeclaredSlots_`, #8864), and `boxLocalSlot` read that
// mark for every capture — including one inside a loop of the accessor body
// itself, where it chose a per-pass snapshot cell.
//
// THE FIX. The accessor binding sites record their slots through #9659's
// `bindInlinedParam`; a capture inside a loop deeper than the binding is in a
// loop of the accessor body, so it skips the mark and takes the one-cell mode
// (the holder nulled at a binding inside a caller loop, so every invocation
// allocates its own cell).
//
// RESIDUAL, DISCLOSED. These programs still LEAK on the fixed compiler, as
// #9648's and #9659's rows do: MEASURED, row 1 leaks exactly what the same
// body as a compiled method leaks (13487 B in 1000 allocations), so the rows
// run under `runAotCheckedLenient`: AddressSanitizer's use-after-free
// detection is live, LeakSanitizer is not. Every row makes 200 accessor
// invocations in-program.
//
// per §27.5, §23.3, §23.4, §28.9, v0.360 (issue #9702)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion under generated-code AddressSanitizer: the
// sanitizer leg really ran (a toolchain SKIP fails the row), the program
// exited normally with the exact expected output, and neither ASan nor the
// runtime's §28.9 over-release check fired. `runAotCheckedLenient` reports a
// sanitizer error or a crash as `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// ROW 1 — the ISSUE'S repro, verbatim: an indexer setter's `string`
// parameter written in the setter's own loop and captured there by a chain.
//
// Every closure of a call's chain reads the parameter's final value, the
// index plus "www": 3 * (len + 3) per call, where len is 3 for j = 0, 6 for
// j in 1..9, 7 for 10..99 and 8 for 100..199 — 18 + 243 + 2700 + 3300 = 6261.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           issue_repro_indexer_setter_param_chain_reads_live_param_spec_27_5_23_4) {
    const std::string source = R"BZL(
module M;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do s := s + "w"; var prev := f; f := lambda(): int => prev() + s.Length; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    var a := 0;
    for var j in 0 ..< 200 do
      h["zz" + (j * 1000).ToString()] := j;
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}

// ROW 2 — the same setter reached through a COMPOUND assignment
// (`h[k] += 1`, lowerIndexerCompoundCore, which spills each index once for
// both accessor bodies). §6.6 invokes the setter once per statement; its
// parameter is the same one variable for that invocation. Same sum, 6261.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           compound_assignment_setter_param_chain_reads_live_param_spec_27_5_6_6) {
    const std::string source = R"BZL(
module M;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do s := s + "w"; var prev := f; f := lambda(): int => prev() + s.Length; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    var a := 0;
    for var j in 0 ..< 200 do
      h["zz" + (j * 1000).ToString()] += 1;
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}

// ROW 3 — the indexer declared on a GENERIC class (the setter is inlined
// under the receiver's substitution). Same sum, 6261.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           generic_class_indexer_setter_param_chain_reads_live_param_spec_27_5_23_4) {
    const std::string source = R"BZL(
module M;
import System;
public class H<T>
  public F: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do s := s + "w"; var prev := f; f := lambda(): int => prev() + s.Length; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H<string>();
    var a := 0;
    for var j in 0 ..< 200 do
      h["zz" + (j * 1000).ToString()] := j;
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}

// ROW 4 — the chain a call stores is CALLED AFTER THE NEXT CALL (the
// setter is inlined inside the caller's loop, so each invocation must get —
// and keep — its own cell), and the same setter inlined into a helper with
// no loop of its own. Each call's chain still reads that call's final value:
// both sums are 6261.
//
// RED on the base: heap-use-after-free in `lam$5`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           setter_chain_kept_past_next_set_and_from_loopless_caller_spec_27_5_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do s := s + "w"; var prev := f; f := lambda(): int => prev() + s.Length; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method SetOnce(h: H, j: int): int
    h["zz" + (j * 1000).ToString()] := j;
    return h.F();
  end SetOnce;
  public static method Main(): int
    var h := new H();
    var a := 0;
    var prevF: () -> int := lambda() => 0;
    for var j in 0 ..< 200 do
      h["zz" + (j * 1000).ToString()] := j;
      a := a + prevF();
      prevF := h.F;
    end for;
    a := a + prevF();
    var b := 0;
    for var j in 0 ..< 200 do b := b + SetOnce(h, j); end for;
    Console.WriteLine($"{a} {b}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261 6261\n");
}

// ROW 5 — a RECORD's read-write indexer in §9.4's mediating shape (§23.4:
// the setter's only store lands beyond the class-typed `Hd` hop). Same sum,
// 6261.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           record_indexer_mediating_setter_param_chain_reads_live_param_spec_27_5_23_4) {
    const std::string source = R"BZL(
module M;
import System;
public class Sink
  public F: () -> int := lambda() => 0;
end Sink;
public record R(Hd: Sink)
  public property [s: string]: int
    get => s.Length;
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do s := s + "w"; var prev := f; f := lambda(): int => prev() + s.Length; end for;
      Hd.F := f; end;
  end;
end R;
public class Program
  public static method Main(): int
    var k := new Sink();
    var r := new R(k);
    var a := 0;
    for var j in 0 ..< 200 do
      r["zz" + (j * 1000).ToString()] := j;
      a := a + k.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}

// ROW 6 — the indexer setter's implicit `value` (§23.3: "It is a parameter
// of the setter"), written in the setter's loop and captured by the chain.
// `value` is the same strings as rows 1-5's index: 6261.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           indexer_setter_value_written_in_loop_chain_reads_live_value_spec_27_5_23_3) {
    const std::string source = R"BZL(
module M;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property [i: int]: string
    get => "x";
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do value := value + "w"; var prev := f; f := lambda(): int => prev() + value.Length; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    var a := 0;
    for var j in 0 ..< 200 do
      h[j] := "zz" + (j * 1000).ToString();
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}

// ROW 7 — the same `value` shape on a block-form PROPERTY setter
// (lowerPropertySet's instance arm, the same inlined binding). 6261.
//
// RED on the base: heap-use-after-free in `lam$4`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           property_setter_value_written_in_loop_chain_reads_live_value_spec_27_5_23_3) {
    const std::string source = R"BZL(
module M;
import System;
public class H
  public F: () -> int := lambda() => 0;
  public property P: string
    get => "x";
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do value := value + "w"; var prev := f; f := lambda(): int => prev() + value.Length; end for;
      F := f; end;
  end;
end H;
public class Program
  public static method Main(): int
    var h := new H();
    var a := 0;
    for var j in 0 ..< 200 do
      h.P := "zz" + (j * 1000).ToString();
      a := a + h.F();
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}

// ROW 8 — the STATIC property setter's `value` (lowerPropertySetValue's static
// arm, the same inlined binding); the chain is called at the setter's end and
// its sum stored in a static `int`. 6261.
//
// RED on the base: heap-use-after-free in `lam$3`.
BEZEL_TEST(inlined_accessor_param_closure_chain_in_loop_shared_cell_uaf_9702,
           static_property_setter_value_written_in_loop_chain_reads_live_value_spec_27_5_23_3) {
    const std::string source = R"BZL(
module M;
import System;
public class H
  public static R: int := 0;
  public static property P: string
    get => "x";
    set => do var f: () -> int := lambda(): int => 0;
      for var q in 0 ..< 3 do value := value + "w"; var prev := f; f := lambda(): int => prev() + value.Length; end for;
      R := f(); end;
  end;
end H;
public class Program
  public static method Main(): int
    var a := 0;
    for var j in 0 ..< 200 do
      H.P := "zz" + (j * 1000).ToString();
      a := a + H.R;
    end for;
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "6261\n");
}
