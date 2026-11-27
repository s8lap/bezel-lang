// Regression test for issue #9659 — the INLINED-constructor residual of
// #9648. A by-value parameter of a constructor whose body the backend INLINES
// at the `new` site (a record's body constructor, a generic class's
// constructor), written inside a loop of that body and captured there by a
// closure CHAIN (`f := lambda() => prev() + s.Length`), was boxed into a
// per-iteration SNAPSHOT cell, so a closure kept alive past its iteration read
// a string the next pass's write had released: a heap-use-after-free.
//
// THE RULE. §27.5 (v0.360): "Modifications to a captured variable inside the
// lambda are visible outside, and vice versa." Only a `for` variable and a
// local declared inside a loop body get a fresh binding per iteration, so a
// constructor parameter is ONE variable for the constructor's activation —
// and a NEW variable for every activation, i.e. every construction. §28.9: no
// read of a released object.
//
// THE DEFECT. `boxLocalSlot` (src/codegen/LlvmBackend_Layout.cpp) takes the
// by-VALUE mode for a slot with a re-initialising store in the capture site's
// block. #9648 exempted a parameter of the function being emitted, recognised
// by its prologue bind store of an `llvm::Argument`; an inlined constructor's
// parameters are bound to fresh slots at the call site, in the CALLER's
// function, so they kept the snapshot choice. Moving them to the one-cell
// (guarded) mode exposed a second hazard, which the unwritten parameter
// already had on the base (row 4): the guarded cell holder is an entry-block
// alloca of the CALLER, so a constructor inlined inside a caller loop shared
// one cell across constructions, and a closure kept from one construction
// read the value the next construction's binding wrote over it.
//
// THE FIX. The inlined-constructor binding sites record each parameter slot
// with its binding store and the loop depth at the binding
// (`bindInlinedCtorParam`); a capture inside a loop deeper than that depth is
// in a loop of the inlined body, so the parameter takes the one-cell mode
// there. The holder is nulled at the binding when the binding sits inside a
// caller loop, and the frame's counted reference on the cell is dropped at
// the end of the constructor body's own scope (where the parameter is
// declared), not the caller's root scope, so each construction gets — and
// gives back — its own cell.
//
// RESIDUAL, DISCLOSED. These programs still LEAK on the fixed compiler, as
// #9648's rows do (the chain's per-iteration `prev` capture cells and the
// written captured string's last value; the generic rows leak exactly what
// the compiled class constructor twin leaks), so the string rows run under
// `runAotCheckedLenient`: AddressSanitizer's use-after-free detection is live,
// LeakSanitizer is not. Every row makes 200 constructions in-program.
//
// per §27.5, §28.9, v0.360 (issue #9659)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

// ROW 1 — the ISSUE'S record body constructor repro, verbatim.
//
// Every closure of a chain reads the parameter's final value "ab2000" (6),
// so each construction's `V` is 18 and the caller sums 200: 3600.
//
// RED on the base: heap-use-after-free in `lam$1`.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           issue_repro_record_ctor_chain_reads_live_param_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
record R
  public V: int;
  public constructor(s: string, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.V := f();
  end constructor;
end R;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var r := new R("zz" + j.ToString(), 3);
      total := total + r.V;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "3600\n");
}

// ROW 2 — the ISSUE'S generic class constructor repro, verbatim.
//
// `V` and the stored chain `F` each read "ab2000" three times: 36 per
// construction, 7200 in all.
//
// RED on the base: heap-use-after-free in `lam$1`.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           issue_repro_generic_ctor_chain_reads_live_param_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class G<T>
  public V: int;
  public F: () -> int;
  public constructor(s: string, n: int, k: T)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.V := f();
    this.F := f;
  end constructor;
end G;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var g := new G<int>("zz" + j.ToString(), 3, j);
      total := total + g.V + g.F();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "7200\n");
}

// ROW 3 — the generic constructor's stored chain is called only AFTER the
// NEXT construction, and each construction writes a value of a different
// length (`k` = j * 10000). Each construction is its own activation, so its
// chain reads ITS parameter's final value: sum over j of
// 3 * len("ab" + (2000 + j * 10000)) = 5067. A cell shared across
// constructions reads the next construction's value instead (MEASURED 5076
// with the one-cell mode alone, before the per-construction holder).
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           generic_ctor_chain_called_after_next_construction_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class G<T>
  public F: () -> int;
  public constructor(s: string, n: int, k: int, t: T)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000 + k).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.F := f;
  end constructor;
end G;
public class Program
  public static method Main(): int
    var total := 0;
    var prevF: () -> int := lambda() => 0;
    for var j in 0 ..< 200 do
      var g := new G<int>("zz" + j.ToString(), 3, j * 10000, j);
      total := total + prevF();
      prevF := g.F;
    end for;
    total := total + prevF();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "5067\n");
}

// ROW 4 — the UNWRITTEN twin of row 3: the parameter is only captured in
// the constructor's loop (the one-cell mode on the base too), and the chain
// is called after the next construction. Expected sum over j of
// 3 * len("zz" + (j * 100000)) = 5655.
//
// RED on the base: heap-use-after-free in `lam$2` — the next
// construction's binding wrote into the one cell both constructions shared.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           generic_ctor_unwritten_param_chain_called_after_next_construction_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class G<T>
  public F: () -> int;
  public constructor(s: string, n: int, t: T)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.F := f;
  end constructor;
end G;
public class Program
  public static method Main(): int
    var total := 0;
    var prevF: () -> int := lambda() => 0;
    for var j in 0 ..< 200 do
      var g := new G<int>("zz" + (j * 100000).ToString(), 3, j);
      total := total + prevF();
      prevF := g.F;
    end for;
    total := total + prevF();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "5655\n");
}

// ROW 5 — the VALUE-typed (`int`) twin in a record constructor: `k := i + 1`
// in the loop, every closure reads the final `k` (3), so each `V` is 9 and the
// caller sums 1800. A plain `runAot` row: the snapshot mode is not a crash
// here, it is the wrong VALUE.
//
// RED on the base: prints 1200 (per-pass snapshots 1 + 2 + 3).
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           record_ctor_int_param_chain_reads_one_cell_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
record R
  public V: int;
  public constructor(k: int, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      k := i + 1;
      var prev := f;
      f := lambda() => prev() + k;
    end for;
    this.V := f();
  end constructor;
end R;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var r := new R(j, 3);
      total := total + r.V;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    const JitResult r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1800\n"));
}

// ROW 6 — a NESTED inlined construction: the record constructor of row 1 is
// inlined inside a loop of a generic class constructor, itself inlined in
// `Main`'s loop. Each record reads "ab2000" three times (18), two per
// class instance, 200 instances: 7200.
//
// RED on the base: heap-use-after-free in `lam$1`.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           record_ctor_inlined_in_generic_ctor_loop_chain_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
record R
  public V: int;
  public constructor(s: string, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.V := f();
  end constructor;
end R;
public class G<T>
  public V: int;
  public constructor(m: int, t: T)
    this.V := 0;
    for var q in 0 ..< m do
      var r := new R("q" + q.ToString(), 3);
      this.V := this.V + r.V;
    end for;
  end constructor;
end G;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var g := new G<int>(2, j);
      total := total + g.V;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "7200\n");
}

// ROW 7 — the record constructor inlined OUTSIDE any caller loop (in a
// method `Main` calls 200 times): the binding depth is 0 and the
// constructor's own loop is the only one. Expected 3600, as in row 1.
//
// RED on the base: heap-use-after-free in `lam$1`.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           record_ctor_outside_caller_loop_chain_reads_live_param_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
record R
  public V: int;
  public constructor(s: string, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.V := f();
  end constructor;
end R;
public class Program
  public static method Make(j: int): int
    var r := new R("zz" + j.ToString(), 3);
    return r.V;
  end Make;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Make(j);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "3600\n");
}

// ROW 8 — row 4 inside a caller with an `ensures` clause, where the cell's
// counted reference is dropped in the caller's contract epilogue: the
// holder reset at the binding still gives each construction its own cell.
// Expected 5655, as in row 4.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(inlined_ctor_param_closure_chain_in_loop_shared_cell_uaf_9659,
           generic_ctor_in_ensures_caller_chain_called_after_next_construction_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class G<T>
  public F: () -> int;
  public constructor(s: string, n: int, t: T)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.F := f;
  end constructor;
end G;
public class Program
  public static method Run(m: int): int
    ensures(result >= 0)
    var total := 0;
    var prevF: () -> int := lambda() => 0;
    for var j in 0 ..< m do
      var g := new G<int>("zz" + (j * 100000).ToString(), 3, j);
      total := total + prevF();
      prevF := g.F;
    end for;
    total := total + prevF();
    return total;
  end Run;
  public static method Main(): int
    Console.WriteLine($"{Run(200)}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "5655\n");
}
