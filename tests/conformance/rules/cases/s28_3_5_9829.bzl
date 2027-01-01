//! case: s28_3_5_9829
//! doc: spec
//! section: 28.3.5
//! title: a record of an outer borrow and an int from the payload may be captured and stored
//! rule: any other `owned` argument, and a `null`-literal, other value-typed or other runtime-managed argument, contributes nothing.
//! cites: 28.3.5, 28.3.8, 35.5, 9.7
//! expect: run
//! stdout: 21307
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe V13). H(r, b.v) carries the
//!   borrow of other (declared before f, so f's scope does not enclose other's) and an int copied
//!   out of b, which contributes nothing, so the stored closure's source is other alone. Trace:
//!   each iteration adds x.Inner2.I.v + x.K = 7 + i; the sum is 7 * 200 + 19900 = 21300, plus
//!   other.v = 7: 21307. Green on the base too.
//!   Corrected for #10699: the closure was stored by `fs.Add(...)` in a local array, and "While its
//!   source set is non-empty, a function value may not be stored in a field, in any collection"
//!   (§39.1, the sink rule, v0.388). It now goes to the local f, whose scope other's encloses.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record R(I: Box);
public record H(Inner2: R, K: int);

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var other := new Box(7);
    var f := lambda(): int => 0;
    var ss := new Array<() -> string>();
    var rs := new Array<R>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(var b) => do var r := new R(other); var x := new H(r, b.v); f := lambda() => x.Inner2.I.v + x.K; end,
        Empty => ()
      end;
      total := total + f();
      i := i + 1;
    end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
