// Codegen — issue #9551: the `out` twin of #9457. A callee that stores a
// BORROW of a source field into the CALLER's `out` slot of function type left
// that slot naming a closure nobody owns — a heap-use-after-free once the
// callee replaces the source, and an over-release once the slot's owner (a
// class field) disposes it.
//
// THE RULE.
//   §22.3 (v0.360), *`out` is copy-out-on-normal-return*: the value the
//     callee leaves in the formal is the one the caller's location holds after
//     the call.
//   §28.3 (v0.360), *Function-typed holders*: "a location reached through a
//     `ref` or `out` parameter" is one of the holders of a function value.
//   §28.3.1 (v0.360) rule 5 *Atoms*: "Reads of storage lend: a field,
//     property, indexer, or slot read is a borrow whose source is the
//     storage's holder."
//   §28.9 (v0.360), *Runtime-managed types*: a function value is
//     runtime-managed, so every reference to one is given back exactly once.
//
// THE DEFECT. #9457's fix gave a store through a function-typed `ref` formal
// the slot's own reference (`lowerClosureRefParamStore`), and declined the
// `out` spelling. The `out` store stayed a PLAIN store: the caller's slot
// held a pointer it did not own. MEASURED on r30-c1 (78c1a4eb6), 200
// iterations under `bezelc --sanitize=address`: the issue's program dies with
// a heap-use-after-free; a callee that stores the borrow ONCE and replaces
// nothing aborts with "bezel: fatal: refcount over-release (closure)" (the
// recipient field and the source field both release the one reference); so
// do the forwarded and the loop spellings below.
//
// THE FIX. The ONE predicate #9457 created (`closureRefParamStoreDisciplineFires`)
// admits the plain `out` spelling of a function-typed formal, and both sides
// ask it: the callee's store takes the slot's own reference (load-old →
// retain-or-transfer-new → store-new → release-old), and every caller slot it
// can be handed holds a reference the slot owns or null (a field, a local, a
// null-initialised `out _` scratch, an indexer / property bracket whose
// write-back gives the slot's reference back).
//
// THE ROWS (oracle: `runAotChecked`). Each is RED on r30-c1 and GREEN,
// leak-free, with the fix.
//   1. the issue's literal repro, verbatim;
//   2. a callee that stores the borrow ONCE and replaces nothing;
//   3. the same store through a FORWARDED `out` formal (`Fwd(out x, src)`
//      calling `Borrow(out x, src)`);
//   4. the store inside a LOOP (three stores of the same borrow);
//   5. a `ref` formal forwarded to the `out` formal (`Fwd(ref x, src)`
//      calling `Borrow(out x, src)`): the forward graph's `out` edge;
//   6. an INDEXER slot (`out arr[0]`) and 7. a PROPERTY (`out p.Fn`): the
//      §22.3 copy-in / copy-out bracket, whose write-back gives the slot's
//      own reference back once the setter has taken the element's;
//   8. a fresh closure into an inline `out var` recipient, 9. into an
//      INITIALISED local (the store releases the initial closure), 10. into a
//      local a lambda captured first, 11. into an `out _` discard: the
//      recipient owns the store's reference and gives it back once.
// One base-green CONTROL: a borrow into an `out var` recipient (on r30-c1 the
// store took no reference; now the recipient must give back the one it takes).
//
// THE CALLER SIDE (§22.3 / §22.4). A local filled through such an `out` formal
// is classified as the `:=` reassignment arm classifies it (the slot owns
// what the call leaves in it), a no-initializer closure local so filled is a
// release candidate, and an `out var` recipient that never escapes has its
// scope-end release armed (and its slot nulled, for the next iteration's
// release-of-prior).

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error fired; a marker otherwise. The exit code is asserted too, because a
// program that aborted on the over-release guard — or died on the
// use-after-free — produces no stdout at all.
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

// Row 1 — the issue's repro, verbatim (issue #9551's own program).
const char* kIssueRepro = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static cnt: int;
  public static method Bump(h: Hold): bool
    cnt := cnt + 1;
    var n := cnt;
    h.F := lambda() => n + 100;
    return n mod 3 <> 0;
  end Bump;
  public static method Many(out x: () -> int, src: Hold)
    x := src.F;
    while Bump(src) do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(out a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 2 — the borrow stored ONCE, the source never replaced: the recipient
// field and the source field each release the closure on disposal.
const char* kStoreOnceNoReplace = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Fresh(out x: () -> int) x := lambda() => 7; end Fresh;
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2); Borrow(out a.F, b); sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 3 — the store reached through a FORWARDED `out` formal.
const char* kForwardedOut = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; src.F := lambda() => 9; end Borrow;
  public static method Fwd(out x: () -> int, src: Hold) Borrow(out x, src); end Fwd;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2); Fwd(out a.F, b); sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 4 — the store inside a LOOP.
const char* kLoopStore = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Fill(out x: () -> int, src: Hold)
    x := lambda() => 0;
    for var k in 0 ..< 3 do x := src.F; end for;
  end Fill;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2); Fill(out a.F, b); sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 5 — a `ref` formal forwarded to the `out` formal.
const char* kRefForwardedToOut = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; src.F := lambda() => 9; end Borrow;
  public static method Fwd(ref x: () -> int, src: Hold) Borrow(out x, src); end Fwd;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2); Fwd(ref a.F, b); sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 6 — an indexer slot `out arr[0]` (the §22.3 bracket).
const char* kIndexerSlot = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; src.F := lambda() => 9; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var arr: Array<() -> int> := [lambda() => 1];
      Borrow(out arr[0], b); sum := sum + arr[0]() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 7 — a property `out p.Fn` (the §22.3 bracket).
const char* kPropertySlot = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class P
  private f: () -> int;
  public constructor() f := lambda() => 1; end constructor;
  public property Fn: () -> int
    get => f;
    set => f := value;
  end Fn;
end P;
public class Program
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; src.F := lambda() => 9; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var p := new P(); Borrow(out p.Fn, b); sum := sum + p.Fn() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 8 — a FRESH closure stored into an inline `out var` recipient in a
// loop: the recipient owns the store's reference and releases it at scope
// end (the slot is nulled for the next iteration's release-of-prior).
const char* kFreshIntoOutVar = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Fresh(out x: () -> int) x := lambda() => 7; end Fresh;
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      Fresh(out var f); sum := sum + f();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 9 — an INITIALISED local filled through `out`: the store releases the
// initial closure and the local owns the borrow's new reference.
const char* kInitLocalOut = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Fresh(out x: () -> int) x := lambda() => 7; end Fresh;
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var f: () -> int := lambda() => 1; Borrow(out f, b); sum := sum + f() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 10 — the local is CAPTURED by a lambda before the `out` fill, and the
// callee replaces the source field after the store.
const char* kCapturedLocalOut = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; src.F := lambda() => 9; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); var f: () -> int := lambda() => 1; var g := lambda() => f();
      Borrow(out f, b); sum := sum + g() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 11 — a FRESH closure stored through `out _`: the discard scratch owns
// the store's reference and gives it back after the call.
const char* kFreshIntoDiscard = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Fresh(out x: () -> int) x := lambda() => 7; end Fresh;
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      Fresh(out _); sum := sum + 1;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Control (base-green) — a borrow stored into an inline `out var` recipient:
// the store's reference is the recipient's to give back, exactly once.
const char* kBorrowIntoOutVar = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Fresh(out x: () -> int) x := lambda() => 7; end Fresh;
  public static method Borrow(out x: () -> int, src: Hold) x := src.F; end Borrow;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2); Borrow(out var f, b); sum := sum + f() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Row 1. On r30-c1 the closure `Bump` allocated is freed by the source field's
// store while the caller's `out` field still names it (heap-use-after-free).
BEZEL_TEST(codegen_out_param_closure_store_9551,
           issue_repro_out_slot_store_keeps_the_borrow_alive_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kIssueRepro), "160400\n");
}

// Row 2. On r30-c1: "bezel: fatal: refcount over-release (closure)", exit 134.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           store_once_without_replace_out_slot_is_not_a_double_release_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kStoreOnceNoReplace), "800\n");
}

// Row 3. The forward graph resolves `Fwd`'s `out` forward to `Borrow`'s
// formal, so both fire and the slot is handed on owning its value.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           forwarded_out_formal_store_keeps_its_own_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kForwardedOut), "2200\n");
}

// Row 4. Each iteration's store releases the value the previous one stored.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           loop_store_into_out_slot_releases_each_displaced_value_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kLoopStore), "800\n");
}

// Row 5. The `ref` formal's forward to an `out` formal is an edge of the
// forward graph, so `Fwd` fires with `Borrow`.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           ref_formal_forwarded_to_out_formal_store_keeps_its_own_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kRefForwardedToOut), "2200\n");
}

// Row 6. The bracket slot starts null (no getter call for `out`, §22.3); the
// callee's store takes the slot's reference and the write-back returns it.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           indexer_slot_out_bracket_gives_the_slot_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kIndexerSlot), "2200\n");
}

// Row 7. The property twin of row 6.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           property_out_bracket_gives_the_slot_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kPropertySlot), "2200\n");
}

// Row 8. On r30-c1 every iteration's fresh closure leaked (12800 B in 200
// allocations under LSan).
BEZEL_TEST(codegen_out_param_closure_store_9551,
           fresh_closure_into_out_var_recipient_is_released_spec_22_3_22_4_28_9) {
    BEZEL_EXPECT_EQ(runOut(kFreshIntoOutVar), "1400\n");
}

// Row 9. On r30-c1 the initial closure leaked every iteration.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           initialised_local_filled_through_out_releases_the_displaced_value_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kInitLocalOut), "800\n");
}

// Row 10. On r30-c1 a heap-use-after-free (the captured local's stored borrow
// was freed by the source field's replacement).
BEZEL_TEST(codegen_out_param_closure_store_9551,
           captured_local_filled_through_out_keeps_the_borrow_alive_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kCapturedLocalOut), "2200\n");
}

// Row 11. On r30-c1 every iteration's fresh closure leaked (12800 B in 200
// allocations under LSan).
BEZEL_TEST(codegen_out_param_closure_store_9551,
           fresh_closure_into_out_discard_is_released_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kFreshIntoDiscard), "200\n");
}

// Control: green on r30-c1 too (the callee took no reference); pins that the
// reference the store now takes is given back by the `out var` recipient.
BEZEL_TEST(codegen_out_param_closure_store_9551,
           control_borrow_into_out_var_recipient_gives_its_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kBorrowIntoOutVar), "800\n");
}
