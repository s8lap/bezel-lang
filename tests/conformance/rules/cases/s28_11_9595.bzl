//! case: s28_11_9595
//! doc: spec
//! section: 28.11
//! title: a capture-free lambda stored into an outer collection from an owning-match arm is admitted
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer, or through an `out` or `ref` parameter
//! cites: 28.3, 28.3.8, 35.5
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r13). The lambda captures nothing, so its
//!   source set is empty and the rule bars only a non-empty set: storing it into the outer fs from the arm is
//!   admitted. Hand trace: 200 stored closures each returning 3, 600. Admitting control for the #9752 lambda-body
//!   walk; same output on the base.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public choice OSlot
  Empty,
  Has(owned b: Box);
end OSlot;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          fs.Add(lambda() => 3);
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
    for var g in fs do total := total + g(); end for;
    Console.WriteLine(total);
  end Main;
end Program;
