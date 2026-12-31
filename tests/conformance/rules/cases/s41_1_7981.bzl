//! case: s41_1_7981
//! doc: spec
//! section: 41.1
//! title: a record may be built from a component of an element of a fresh copy
//! rule: A component of a record that is read so carries the record's sources
//! cites: 41.1, 9.7
//! expect: run
//! output: 5
//!   disposed 1
//! issue: 11638
module Conf;

import System.Collections.Generic;
import System.Collections.Linq;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public record Tag(A: Item, B: int);

public class Program
  static method Show(p: Tag): int => p.A.N + p.B;

  public static method Main()
    using var x := new Item(1);
    using var ps: Array<Tag> := [new Tag(x, 2)];
    Console.WriteLine(Show(new Tag(ps.ToArray()[0].A, 4)));
  end Main;
end Program;
