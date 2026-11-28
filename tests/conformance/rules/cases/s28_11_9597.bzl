//! case: s28_11_9597
//! doc: spec
//! section: 28.11
//! title: a store into a collection copied from the outer one is admitted (the copy is arm-local)
//! rule: or is a local of strictly wider scope — is rejected at the store site
//! cites: 28.3, 35.5
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9749 review (r43-rev-c205-9749, probe r16). bs.ToArray() returns a fresh owned copy
//!   (28.3.5), so h is a local of the arm's own block, not of strictly wider scope: h.Add(b) is admitted. Hand
//!   trace: bs stays empty, h holds b alone, 1 per pass, 200 passes: 200. Admitting twin of s28_11_9590 and
//!   s28_11_9591; same output on the base.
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
    var bs := new Array<Box>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var o := OSlot.Has(new Box(i));
      case move o of
        Has(b) => do
          var h := bs.ToArray();
          h.Add(b);
          total := total + h.Count;
        end,
        Empty => do end
      end case;
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
