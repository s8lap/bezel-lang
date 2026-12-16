//! case: s9_4_9716
//! doc: spec
//! section: 9.4
//! title: a member storing a record built from the receiver's string field in a
//!   class field keeps it readable
//! rule: For the whole activation `this` denotes that value — its own bytes, the
//!   references it holds included, though not the objects those references name
//! cites: 9.4, 9.7
//! expect: run
//! output: 3
//!   r2
//! issue: 10729
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10729 (conservative-escape control), probe c3/s29).
module Conf;
// trace: each Take builds Inner from that iteration's this.T and stores it in b.inner, returning 1; total is 3; the final b.inner.T is r2.
public record Inner(T: string)
end Inner;
public class Box
  public inner: Inner;
  public constructor(i: Inner)
    this.inner := i;
  end constructor;
end Box;
public record Rec(N: int, T: string)
  public method F(b: Box): int
    b.inner := new Inner(this.T);
    return 1;
  end F;
end Rec;
public class Program
  static method Take(e: Rec, b: Box): int
    return e.F(b);
  end Take;
  public static method Main()
    var b := new Box(new Inner("init"));
    var total := 0;
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"r{i}");
      total := total + Take(r, b);
    end for;
    Console.WriteLine(total);
    Console.WriteLine(b.inner.T);
  end Main;
end Program;
