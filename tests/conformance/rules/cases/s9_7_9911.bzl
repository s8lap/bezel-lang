//! case: s9_7_9911
//! doc: spec
//! section: 9.7
//! title: a record built from the payload leaves the owning match as the arm's value
//! rule: A borrow-bearing record value may not outlive the source of any borrow it contains.
//! cites: 9.7, 35.5
//! expect: reject
//! diagnostic: outlive
//! notes: Harvested from the #9751 review (r43-rev-c304-9751, probe X30). The value of the match
//!   expression is a record that carries b, an owned local of the arm body's scope, which the
//!   construct disposes at the end of the arm; the value is read after that (rr.I.v). Delete
//!   test: an arm value of new R(other) alone compiles. Green on staging (fix #9751).
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record R(I: Box);

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var other := new Box(7);
    var fs := new Array<() -> int>();
    var ss := new Array<() -> string>();
    var rs := new Array<R>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      var rr := (case move o of Has(var b) => new R(other) with(I := b), Empty => new R(other));
      total := total + rr.I.v;
      i := i + 1;
    end;
    for var g in fs do total := total + g(); end;
    for var s in ss do total := total + s().Length; end;
    Console.WriteLine(total + other.v + rs.Count);
  end Main;
end Program;
