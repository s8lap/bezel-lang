// Codegen — issue #10425: a by-value FUNCTION-TYPED PARAMETER handed to an
// `out` (or `ref`) ARGUMENT. The callee's store through the aliased slot is a
// +1-SLOT store — it loads the slot's old value, takes a reference to the new
// one and RELEASES the old one — but a by-value parameter holds a +0 BORROW of
// the caller's value under the uniform protocol (§28.9, v0.361: "a parameter
// is +0"). The release-old therefore gave back a reference the frame never
// owned: the CALLER's own. The caller's closure was freed under it, and the
// caller then read the freed cell — a heap-use-after-free.
//
// THE RULE.
//   §22.3 (v0.361), *Parameter modifiers*: a `ref`/`out` argument is an
//     assignable location — "a mutable local variable, a parameter ...", and a
//     by-value parameter is one — and the callee's store replaces the
//     location's value.
//   §28.3 (v0.361), *Function-typed holders*: "a location reached through a
//     `ref` or `out` parameter" is one of the holders of a function value, so
//     the slot's reference is the holder's to give back.
//   §28.9 (v0.361), *Runtime-managed types*: a function value's closure object
//     is released once, when its last holder lets go, and stays callable while
//     a holder holds it.
//
// THE DEFECT. MEASURED on r30-c1 (the issue's literal program, 200 iterations,
// `bezelc --sanitize=address`): a heap-use-after-free in `main` — the closure
// `Mk` allocated is freed by bz_closure_release inside the callee's store,
// while `main` still holds it. The `ref` twin (row 2) is the same defect with
// the `ref` spelling: the same store, the same over-release.
//
// THE FIX. The frame must OWN the value in a slot it hands to a `ref`/`out`
// argument: the +1 the uniform protocol withholds from a parameter is minted
// at bind and given back at scope end — the discipline an ASSIGNED parameter
// already gets (retainAssignedClosureParams) and the one the `string` twin
// got in #5253. The callee's release-old then gives back exactly the frame's
// reference, and the value the callee leaves in the slot is the frame's to
// release.
//
// THE ROWS (oracle: `runAotChecked` — the generated code runs under ASan/LSan,
// so a use-after-free and a leak both fail the row). Each is RED on r30-c1
// (heap-use-after-free) and GREEN, leak-free, with the fix.
//   1. the issue's literal repro, verbatim;
//   2. the `ref` twin (the same store, the `ref` spelling);
//   3. the parameter read BY VALUE (a borrow) before the `out` call — the
//      borrow must stay valid across the call;
//   4. the parameter handed to TWO `out` calls — each call's release-old
//      gives back the frame's own reference.
//
// Two shapes are GREEN on r30-c1 (the base), so they are NOT rows here (a
// gtest row that is green on the base pins nothing): the parameter CAPTURED
// by a lambda before the `out` call (the capture cell keeps the closure
// alive on the base too) and a `ref` callee that only READS its formal (the
// promotion the fix mints is balanced there as well). Both are left in
// `corpus-candidates/` for the harvest lane.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error fired; a marker otherwise. The exit code is asserted too, because a
// program that died on the use-after-free — or that LSan reported as leaking
// — produces no stdout at all.
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

// Row 1 — the issue's repro, verbatim (issue #10425's own program).
const char* kIssueRepro = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Set(out g: (() -> int)?, n: int) g := Mk(n); end Set;
  public static method UseP(f: (() -> int)?, n: int): int
    Set(out f, n);
    return f!();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + UseP(null, i);
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

// Row 2 — the `ref` twin: the same store through a `ref` formal.
const char* kRefTwin = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Swap(ref g: (() -> int)?, n: int) g := Mk(n); end Swap;
  public static method UseP(f: (() -> int)?, n: int): int
    Swap(ref f, n);
    return f!();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + UseP(null, i);
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

// Row 3 — the parameter is read BY VALUE (a borrow, §28.3) before the `out`
// call, and the borrow must stay valid across it.
const char* kOutAndByValue = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Set(out g: (() -> int)?, n: int) g := Mk(n); end Set;
  public static method Call(f: (() -> int)?): int
    if f <> null then return f!(); end if;
    return 0;
  end Call;
  public static method UseP(f: (() -> int)?, n: int): int
    var a := Call(f);
    Set(out f, n);
    return a + Call(f);
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

// Row 4 — the parameter handed to TWO `out` calls: each call's release-old
// gives back the frame's own reference, and the value the second call leaves
// in the slot is the frame's to release.
const char* kOutTwice = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Set(out g: (() -> int)?, n: int) g := Mk(n); end Set;
  public static method UseP(f: (() -> int)?, n: int): int
    Set(out f, 1);
    Set(out f, 2);
    return f!();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Row 1. On r30-c1 the closure `Mk` allocated is freed by bz_closure_release
// inside the callee's store while `main` still holds it (heap-use-after-free).
BEZEL_TEST(codegen_out_param_closure_param_10425,
           issue_repro_out_argument_over_releases_the_callers_borrow_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kIssueRepro), "40600\n");
}

// Row 2. The `ref` spelling of the same store: the same over-release.
BEZEL_TEST(codegen_out_param_closure_param_10425,
           ref_argument_over_releases_the_callers_borrow_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRefTwin), "40600\n");
}

// Row 3. The by-value read before the call is a borrow of the caller's
// closure; the call must not free it.
BEZEL_TEST(codegen_out_param_closure_param_10425,
           out_argument_keeps_the_by_value_borrow_alive_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kOutAndByValue), "21500\n");
}

// Row 4. Two `out` calls on the same parameter: each release-old gives back
// the frame's own reference.
BEZEL_TEST(codegen_out_param_closure_param_10425,
           two_out_arguments_release_only_the_frames_own_reference_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kOutTwice), "1200\n");
}

// fix-forward #10425 (§22.3, v0.361): a `ref` argument is a write of the
// parameter only when the callee MAY write the formal. §22.3: "The callee
// must assign every `out` parameter on every normal-completion (return)
// path" — `ref` carries no such guarantee, so a read-only `ref` callee
// consumes nothing. Where the frame's scope-end release of the parameter is
// not armed (an iterator body; a member whose `ensures` reads the
// parameter) the +1 minted at bind for such a callee had no release:
// MEASURED on the unconditional `ref` count (review rev-m173-m178, probes
// a13 / a16), 15200 B in 600 allocations leaked over 200 calls, where
// r30-c1 is clean. Both rows are clean on r30-c1 and RED on the
// unconditional count; the plausible wrong fix they catch is counting every
// `ref` argument as a write.
namespace {
const char* kIteratorReadOnlyRef = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Peek(ref g: () -> int): int return g(); end Peek;
  public static method Gen(f: () -> int, n: int): IEnumerable<int>
    yield return Peek(ref f);
    yield return f() + n;
  end Gen;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(4);
      for var v in Gen(k, i) do total := total + v; end for;
      total := total + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

const char* kEnsuresReadOnlyRef = R"BZL(
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Peek(ref g: (() -> int)?): int return g!(); end Peek;
  public static method UseP(f: (() -> int)?, n: int): int
    ensures(f <> null)
    var a := Peek(ref f);
    return a + n;
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";
}  // namespace

// Row 5. An iterator body passes its parameter to a read-only `ref` callee:
// 200 x (4 + (4 + i) + 4) = 22300, and nothing leaks.
BEZEL_TEST(codegen_out_param_closure_param_10425,
           iterator_read_only_ref_argument_mints_no_unreleased_reference_spec_22_3) {
    BEZEL_EXPECT_EQ(runOut(kIteratorReadOnlyRef), "22300\n");
}

// Row 6. A member whose `ensures` reads the parameter passes it to a
// read-only `ref` callee: 200 x (4 + i + 4) = 21500, and nothing leaks.
BEZEL_TEST(codegen_out_param_closure_param_10425,
           ensures_reading_member_read_only_ref_argument_mints_no_unreleased_reference_spec_22_3) {
    BEZEL_EXPECT_EQ(runOut(kEnsuresReadOnlyRef), "21500\n");
}
