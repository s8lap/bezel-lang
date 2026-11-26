// Codegen — issue #9249: storing a BORROWED field's closure through a `ref`
// function-typed parameter (`x := src.F`) into a caller's CLASS FIELD
// (`Copy(ref a.F, b)`) OVER-RELEASED the closure: the field and the value's
// real owner both released the one reference.
//
// THE RULE.
//   §22.3 (v0.359), *`ref` local and field targets alias*:
//     "A `ref` argument naming a mutable local or writable field is a true
//     alias: callee writes are visible through the caller's location
//     immediately."
//   §28.3.1 (v0.359), rule 5 *Atoms*:
//     "Reads of storage lend: a field, property, indexer, or slot read is a
//     borrow whose source is the storage's holder."
//   §28.9 (v0.359), *Runtime-managed types*: function-typed values are
//     runtime-managed, so every reference to one is released exactly once.
//   So after `Copy(ref a.F, b)` the field `a.F` holds `b.F`'s closure exactly
//   as after the direct store `a.F := b.F`: the field needs its own
//   reference, and the closure it displaced is released once.
//
// THE DEFECT. The callee's store through the alias is a plain store: the
// callee cannot tell a class field (whose holder releases what it holds) from
// a local (released by nobody) or an accessor temporary (whose write-back
// retains), so it takes no reference — and a field holder then released a
// borrow it never owned.
//
// THE FIX (caller side; LlvmBackend_Assign.cpp, `recordClosureFieldRefArg`).
// The CALLER knows the slot is a class field. When the callee is a locally
// compiled, statically dispatched method whose body is only stores
// `x := p.G` from a class field of a by-value class-typed parameter (so it
// takes and gives no reference itself), the caller reads the field before the
// call and, right after it, retains the field's new value and releases the old
// one — the direct `a.F := b.F` store discipline. Locals and accessor targets
// are untouched (rows 4 and 5 pin that: the refuted callee-side retain,
// 891da6130, leaked both).
//
// THE ROWS (oracle: `runAotChecked`, generated-code ASan + LSan on).
//   1. the issue's literal repro, verbatim: RED on r30-c1 (over-release
//      abort, exit 134, no stdout); GREEN and leak-free with the fix.
//   2. the same mechanism over a slot that starts EMPTY (nullable field):
//      RED on r30-c1 (the same abort).
//   3. the +1-PRODUCER control (the callee stores a lambda): GREEN on both
//      arms; RED under a fix that also retains a producer (the extra
//      reference is never given back, so the cell leaks).
//   4. `Copy(ref xs[0], b)` with `xs: Array<() -> int>` (an INDEXER target,
//      copy-in/copy-out): GREEN on r30-c1, RED (LSan leak) on 891da6130.
//   5. `var v: () -> int; Copy(out v, b); v()` (an uninitialised LOCAL):
//      GREEN on r30-c1, RED (LSan leak) on 891da6130.
//
// THE RESIDUAL SHAPES (rows 6-10). The picked narrow fix 98c828d25 summarises
// a callee whose body consists only of `x := p.G` stores. Five more callee
// shapes store the same borrow through the same `ref` parameter and are
// RED on r30-c1 with the same over-release abort:
//   6. a LOOP callee (`for … do x := src.F; end for`) — the loop stores the
//      same borrow of the same field, so the caller's one transfer still
//      leaves the slot owning exactly one reference.
//   7. a callee with TWO `ref` parameters, both naming the same field.
//   8. the same, with the two fields aliasing only at RUN TIME (the caller
//      compares the two field addresses and discharges the field once).
//   9. an EXTENSION callee — statically dispatched and locally compiled, so
//      the body that runs is the body the caller summarises.
//  10. a GENERIC callee — the summary reads the declared types, so the
//      callee's own type parameter cannot change what it stores.
//
// THE LOOP'S CONTROL EXPRESSIONS (rows 11-12). A loop is more than its body:
// the `while` CONDITION and the `for` ITERABLE run before every iteration, and
// code they run can REPLACE the destination field — which releases the value
// the caller's transfer releases again (§28.9: one reference, one release).
// So a callee whose loop control calls something is NOT summarised, and the
// rows below pin the BASE behaviour of such a callee (the program prints its
// sum and exits 0 — the callee is not summarised, so the caller emits no
// transfer). They are RED on a tip that summarises the loop regardless of its
// control expressions (the over-release abort, exit 134).
//
// THE CONTROL EXPRESSIONS THAT RUN USER CODE WITHOUT A CALL NODE (rows 13-20,
// the second fix-forward). The control-expression check is an ALLOW-LIST of
// forms that run no user code. Each row's control expression reaches user code
// through a form an earlier version admitted: a user binary `operator <`
// (§25.1), an interpolation hole's `ToString()` (§18.5), an implicit-`this`
// property getter, a class `=` that invokes `Equals` (§17.3), `in` that calls
// `Contains` (§17.5), another type's static field whose lazy initializer runs
// on first read (§22.13; a `while` condition and a `for` range bound), and a
// user unary `operator -`. Each is RED (exit 134) on the commit before the
// allow-list and prints the base sum with it.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error fired; a marker otherwise. The exit code is asserted too, because a
// program that aborted on the over-release guard produces no stdout at all
// and would otherwise be indistinguishable from "printed the wrong value".
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

// The issue's repro, verbatim (the review lane's p23).
const char* kIssueRepro = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Copy(ref x: () -> int, src: Hold) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      var c := new Hold(3);
      Copy(ref a.F, b);
      Copy(ref a.F, c);
      sum := sum + a.F() + b.F() + c.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The same mechanism over a slot that starts EMPTY, so nothing is displaced
// and the row can run under the full ASan+LSan net. `b.F` holds a closure
// that captures the loop variable; `Copy` stores that BORROW into the
// caller's slot `a.F`; the source holder `b` is disposed at the end of the
// iteration, so the copy must hold a reference of its own to stay callable.
const char* kBorrowCopy = R"BZL(
module M;
import System;
public class Hold
  public F: (() -> int)?;
  public constructor() end constructor;
end Hold;
public class Program
  public static method Copy(ref x: (() -> int)?, src: Hold) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold();
      var b := new Hold();
      b.F := lambda() => i;
      Copy(ref a.F, b);
      sum := sum + a.F!();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The +1-PRODUCER control: the callee stores a LAMBDA it mints, so the
// producer's single reference is transferred into the caller's slot (no
// retain) and the slot owns it.
const char* kProducerCopy = R"BZL(
module M;
import System;
public class Hold
  public F: (() -> int)?;
  public constructor() end constructor;
end Hold;
public class Program
  public static method Reset(ref x: (() -> int)?) x := lambda() => 9; end Reset;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold();
      Reset(ref a.F);
      sum := sum + a.F!();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// An INDEXER target (§22.3 "accessor targets bracket": copy-in / copy-out).
// The write-back stores the callee's value through the array's own setter,
// which takes the element's reference; the callee must take none.
const char* kArrayElemCopy = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Copy(ref x: () -> int, src: Hold) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      var xs: Array<() -> int> := [lambda() => 5, lambda() => 6];
      Copy(ref xs[0], b);
      sum := sum + xs[0]() + xs[1]();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// An uninitialised LOCAL passed `out`: the local is an alias of a slot that
// nothing releases, so the borrowed value stored there must not be retained.
const char* kOutLocalCopy = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Copy(out x: () -> int, src: Hold) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      var v: () -> int;
      Copy(out v, b);
      sum := sum + v();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The LOOP callee (the r5 residual of #9249): the callee's body is a loop
// whose only statement is the store `x := src.F`. The loop may run zero or
// many times, but every value it stores is a borrow of the SAME field of a
// by-value parameter, so the caller's single transfer (retain the field's
// final value, release the one it displaced) leaves the slot owning exactly
// one reference. Before the fix the callee's store was a plain store, so the
// field's holder released a borrow it never owned: the over-release abort.
const char* kLoopCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Many(ref x: () -> int, src: Hold)
    for var k in 0 ..< 5 do x := src.F; end for;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      Many(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The TWO-`ref` callee (the m07 residual of #9249): the callee stores into
// BOTH of its `ref` parameters. Here both arguments name the SAME field, so
// the field is discharged ONCE — the one displaced value must not be
// released twice.
const char* kTwoRefSameField = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method TwoRef(ref x: () -> int, ref y: () -> int, src: Hold) x := src.F; y := src.F; end TwoRef;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      TwoRef(ref a.F, ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The same two-`ref` callee, but the two arguments name fields that ALIAS
// only at RUN TIME (`c` is another name for `a`), so the caller cannot see
// from the syntax that they are one field: the caller's transfer compares
// the two field addresses and discharges the field once.
const char* kTwoRefAliasing = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method TwoRef(ref x: () -> int, ref y: () -> int, src: Hold) x := src.F; y := src.F; end TwoRef;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2); var c := a;
      TwoRef(ref a.F, ref c.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The EXTENSION callee (the q07 residual of #9249): an extension method is
// statically dispatched and, declared in this module, locally compiled, so
// the body that runs IS the body the caller summarises — the same store
// `x := src.F` through the `ref` parameter.
const char* kExtensionCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
extension Hold
  public method CopyE(ref x: () -> int, src: Hold) x := src.F; end CopyE;
end;
public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2); var h := new Hold(9);
      h.CopyE(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The GENERIC callee: a method with its own type parameter. The summary the
// caller uses reads the DECLARED types only, so a type parameter cannot
// change what the callee stores: it still stores a field read of a by-value
// parameter, a borrow, in every instantiation.
const char* kGenericCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Copy<T>(ref x: () -> int, src: Hold, t: T) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Copy<int>(ref a.F, b, 0);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION calls a function that REPLACES the destination field.
// The callee's loop therefore runs code that disposes the value the caller's
// transfer would release again (§28.9: one reference, one release), so the
// callee is NOT summarised and the caller emits no transfer: the base
// behaviour. The program prints its sum (the replacement closure's 77 plus
// the source holder's 2, 200 times) and exits 0.
const char* kWhileCondCalls = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Reset(h: Hold): bool
    h.F := lambda() => 77;
    return false;
  end Reset;
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while Reset(h) do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `for` ITERABLE calls a function that REPLACES the destination field —
// the same hazard as the `while` condition, on the other control expression.
const char* kForIterableCalls = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Empty(h: Hold): owned Array<int>
    h.F := lambda() => 77;
    var e: Array<int> := [];
    return e;
  end Empty;
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    for var k in Empty(h) do x := src.F; end for;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION is `h < src` over two CLASS operands: sema resolves it
// to the user `operator <` (§25.1), a CALL that replaces the destination field.
const char* kWhileCondUserOperator = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
  public static method operator <(a: Hold, b: Hold): bool
    a.F := lambda() => 77;
    return false;
  end operator <;
  public static method operator >(a: Hold, b: Hold): bool => false;
  public static method operator <=(a: Hold, b: Hold): bool => false;
  public static method operator >=(a: Hold, b: Hold): bool => false;
end Hold;
public class Program
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while h < src do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION interpolates a class value: the hole renders through
// the user `ToString()` override (§18.5), a CALL that replaces the field.
const char* kWhileCondInterpToString = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
  public override method ToString(): string
    F := lambda() => 77;
    return "";
  end ToString;
end Hold;
public class Program
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while $"{h}" <> "" do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION is a bare PROPERTY name read through implicit `this`:
// its getter is a CALL that replaces the destination field.
const char* kWhileCondBareProperty = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
  public method Reset(): bool
    F := lambda() => 77;
    return false;
  end Reset;
  public property Flag: bool => Reset();
  public method Many(ref x: () -> int, src: Hold)
    while Flag do x := src.F; end while;
  end Many;
end Hold;
public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      a.Many(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION is `h = src` over two CLASS operands: `=` "invokes
// `Equals`" (§17.3), and the user override replaces the destination field.
const char* kWhileCondUserEquals = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
  public override method Equals(other: Object?): bool
    F := lambda() => 77;
    return false;
  end Equals;
  public override method GetHashCode(): int => 0;
end Hold;
public class Program
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while h = src do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION is `3 in h`: `in` "evaluates to `true` if
// `collection.Contains(x)` is true" (§17.5), a user CALL here.
const char* kWhileCondInContains = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
  public method Contains(k: int): bool
    F := lambda() => 77;
    return false;
  end Contains;
end Hold;
public class Program
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while 3 in h do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION reads ANOTHER type's static field: "a type's static
// fields are initialized lazily on first use" (§22.13), and that type's
// initializer replaces the destination field on the first call.
const char* kWhileCondStaticInit = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Store
  public static readonly G: Hold := new Hold(1);
end Store;
public class Trigger
  public static readonly V: bool := Program.Zap();
end Trigger;
public class Program
  public static method Zap(): bool
    Store.G.F := lambda() => 77;
    return false;
  end Zap;
  public static method Many(ref x: () -> int, src: Hold)
    while Trigger.V do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      Many(ref Store.G.F, b);
      sum := sum + Store.G.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `while` CONDITION applies a user unary `operator -` (§25.1) to a class
// value: a CALL that replaces the destination field.
const char* kWhileCondUserUnary = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public N: int;
  public constructor(n: int) F := lambda() => n; N := n; end constructor;
  public static method operator -(a: Hold): int
    a.F := lambda() => 77;
    return 0;
  end operator -;
end Hold;
public class Program
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while -h > 0 do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The `for` RANGE BOUND reads another type's static field, whose lazy
// initializer (§22.13) replaces the destination field on the first call.
const char* kForRangeBoundStaticInit = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Store
  public static readonly G: Hold := new Hold(1);
end Store;
public class Trigger
  public static readonly V: int := Program.Zap();
end Trigger;
public class Program
  public static method Zap(): int
    Store.G.F := lambda() => 77;
    return 0;
  end Zap;
  public static method Many(ref x: () -> int, src: Hold)
    for var k in 0 ..< Trigger.V do x := src.F; end for;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      Many(ref Store.G.F, b);
      sum := sum + Store.G.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Issue #9249's own program. On r30-c1 it aborts with "bezel: fatal:
// refcount over-release (closure) — two releases for one reference;
// terminating per §28.9" (exit 134) and prints nothing. With the fix it
// prints the sum and is leak-free (each displaced cell released once).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           issue_repro_borrowed_field_stored_through_ref_param_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kIssueRepro), "1600\n");
}

// The borrowed cell copied into the caller's slot stays callable after the
// source's holder is disposed — the field took its own reference — and
// the program is leak-free (the full ASan+LSan net).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           borrowed_source_copy_keeps_the_slot_s_own_reference_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kBorrowCopy), "19900\n");
}

// The +1-producer twin: the producer's single reference is transferred into
// the caller's slot, so nothing leaks and the value is the callee's.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           producer_store_through_ref_param_transfers_its_reference_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kProducerCopy), "1800\n");
}

// The indexer target keeps the copy-in / copy-out discipline: the array's
// write-back takes the element's reference, so the run is leak-free.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           indexer_target_copy_back_takes_the_only_new_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kArrayElemCopy), "1600\n");
}

// An `out` local is a slot nothing releases: storing a borrow there takes no
// reference, so the run is leak-free.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           out_local_borrow_store_takes_no_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kOutLocalCopy), "400\n");
}

// The LOOP callee: the callee's body is a loop of `x := src.F` stores, so
// the value the field ends up holding is still a borrow of a field of an
// object the caller passed in — the field takes its own reference to it, and
// the closure it displaced is released once.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           looping_callee_borrow_store_takes_the_field_s_own_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kLoopCallee), "800\n");
}

// The TWO-`ref` callee, both arguments naming the same field: the field is
// discharged once (the one displaced value is released once).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           two_ref_params_naming_one_field_discharge_it_once_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kTwoRefSameField), "800\n");
}

// The same two-`ref` callee with the two arguments aliasing only at RUN
// TIME: the caller compares the two field addresses and discharges the one
// field once.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           two_ref_params_aliasing_at_run_time_discharge_one_field_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kTwoRefAliasing), "800\n");
}

// The EXTENSION callee: statically dispatched and locally compiled, so the
// same caller-side transfer applies to its store through the `ref` parameter.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           extension_callee_borrow_store_takes_the_field_s_own_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kExtensionCallee), "800\n");
}

// The GENERIC callee: the summary reads the declared types, so the callee's
// own type parameter cannot change the borrow its store puts in the slot.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           generic_callee_borrow_store_takes_the_field_s_own_reference_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kGenericCallee), "800\n");
}

// The `while` CONDITION of the callee calls a function that replaces the
// destination field: the callee is not summarised (its control expressions
// run user code, which can release the value the caller's transfer releases
// again), so the caller emits no transfer and the program prints its sum.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_that_calls_is_not_summarised_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondCalls), "15800\n");
}

// The `for` ITERABLE of the callee calls a function that replaces the
// destination field: the same shape on the other control expression, and the
// same refusal.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           for_iterable_that_calls_is_not_summarised_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kForIterableCalls), "15800\n");
}

// The second fix-forward (rows 13-20): a loop control expression that runs
// user code through a form that is NOT a call node — each refuted the earlier
// summary, which admitted the form and aborted with the over-release (exit
// 134). The callee is not summarised, so the program prints its sum.

// Control expression: user `operator <`.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_user_operator_is_not_summarised_spec_22_3_25_1_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondUserOperator), "15800\n");
}

// Control expression: interpolation hole (user `ToString`).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_interpolation_is_not_summarised_spec_22_3_18_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondInterpToString), "15800\n");
}

// Control expression: implicit-`this` property getter.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_implicit_this_property_is_not_summarised_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondBareProperty), "15800\n");
}

// Control expression: class `=` (user `Equals`).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_class_equality_is_not_summarised_spec_22_3_17_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondUserEquals), "15800\n");
}

// Control expression: `in` (user `Contains`).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_in_operator_is_not_summarised_spec_22_3_17_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondInContains), "15800\n");
}

// Control expression: static field (lazy static initialization).
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_static_field_is_not_summarised_spec_22_3_22_13_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondStaticInit), "15800\n");
}

// Control expression: user unary `operator -`.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           while_condition_user_unary_operator_is_not_summarised_spec_22_3_25_1_28_9) {
    BEZEL_EXPECT_EQ(runOut(kWhileCondUserUnary), "15800\n");
}

// Control expression: range bound reading a static field.
BEZEL_TEST(codegen_ref_param_closure_retain_9249,
           for_range_bound_static_field_is_not_summarised_spec_22_3_22_13_28_9) {
    BEZEL_EXPECT_EQ(runOut(kForRangeBoundStaticInit), "15800\n");
}
