//! case: s29_2_9812
//! doc: spec
//! section: 29.2
//! title: the iteration variable over a borrowing `ToArray()` copy is a borrow and cannot be
//!   moved
//! rule: default iteration is borrowing
//! cites: 29.2, 28.3.7, 28.3
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). `xs.ToArray()` is an
//!   Array<Res> and iterates on the IEnumerable path, so the variable is a borrow of the
//!   element. Accepting twin: s29_2_9813.
module Conf;
import System;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program

  public static method Run(): int
    var s := 0;
    using var xs: OwningArray<Res> := [new Res(1), new Res(2)];
    for var x in xs.ToArray() do
      var y := move x;
      s := s + y.V;
    end for;
    return s;
  end Run;

  public static method Main(): int
    Console.WriteLine(Run());
    return 0;
  end Main;
end Program;
