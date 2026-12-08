//! case: s22_4_8803
//! doc: spec
//! section: 22.4
//! title: an inline out var at a generic out parameter in a 200-iteration
//!   loop sums to 600
//! rule: Its type is inferred from the method's `out` parameter declaration
//! cites: 22.4, 14.5
//! expect: run
//! stdout: 600
//! issue: 8702
//! notes: Harvested from the rev-m12 review (corpus-candidates,
//!   o09_loop_out_var_600).
module Conf;
// trace: Each iteration binds T := Box, TryFirst returns true with r = xs[0], whose Name is "ann" (Length 3). 200 iterations of +3 give 600.

public class Box
  public Name: string;
  public constructor(n: string)
    this.Name := n;
  end constructor;
end Box;
public static class Seq
  public static method TryFirst<T>(xs: Array<T>, out r: T): bool
    r := xs[0];
    return true;
  end TryFirst;
  public static method TryFirstOut1<T>(out r: T, xs: Array<T>): bool
    r := xs[0];
    return true;
  end TryFirstOut1;
end Seq;
public class Program
  public static method Main()
    var xs: Array<Box> := [new Box("ann"), new Box("cho")];
    var total := 0;
    for var i in 0..<200 do
      if Seq.TryFirst(xs, out var r) then
        total := total + r.Name.Length;
      end if;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
