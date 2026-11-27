//! case: s29_2_9810
//! doc: spec
//! section: 29.2
//! title: the iteration variable over an owned temporary `OwningArray` is a borrow and cannot
//!   be moved
//! rule: default iteration is borrowing
//! cites: 29.2, 28.3.7, 28.3
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). OwningArray<T>
//!   implements both iterable interfaces, so the static type picks the IEnumerable path
//!   (29.2): `x` is `__enumerator.Current`, a borrow, and `move x` has nothing to transfer
//!   (the marker on a borrow, 28.3.7). Red on base: the program compiled. Accepting twin:
//!   s29_2_9811.
module Conf;
import System;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program
  public static method MakeArr(): owned OwningArray<Res>
    return [new Res(1), new Res(2)];
  end MakeArr;

  public static method Run(): int
    var s := 0;
    for var x in MakeArr() do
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
