//! case: s27_5_9954
//! doc: spec
//! section: 27.5
//! title: a capturing lambda stored into a field on alternate passes is called through a local copy
//! rule: A lambda captured inside the body sees that iteration's value.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 20000
//! issue: 9569
//! notes: Harvested from the #9569 review (r43-rev-c112-9569, probe p7_field_escape). A plain AOT
//!   run printed this output and aborted with a false over-release before the fix; the verdict is
//!   the output the lambda semantics give. The lambda stored at even i captures that iteration's
//!   i, so f(1) is 1 + i_even on both the even pass and the following odd pass: 2 times the sum
//!   over k of (1 + 2k) = 2 times 10000 = 20000.
module Conf;

public class Slot
  public Cb: ((int) -> int)?;
end Slot;

public class Program
  public static method Main()
    var s := 0;
    var g := new Slot();
    for var i in 0 ..< 200 do
      if i mod 2 = 0 then
        g.Cb := lambda(x: int) => x + i;
      end if;
      var f := g.Cb;
      if f is not null then
        s := s + f(1);
      end if;
    end for;
    Console.WriteLine(s);
  end Main;
end Program;
