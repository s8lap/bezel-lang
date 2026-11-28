//! case: s22_3_9104
//! doc: spec
//! section: 22.3
//! title: an out record never assigned on a throwing path is not copied out and later passes copy out normally
//! rule: on an exception exit the recipient is untouched
//! cites: 22.3, 22.4, 28.9
//! expect: run
//! stdout: 137
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r03_out_throw_before). As
//!   s22_3_9103 but Mk throws before it assigns r; a path that exits by throw carries no assignment
//!   obligation, so the program is legal. 133 passes complete and the last stores RS("p199", 2); the
//!   line is 133 + 4 = 137.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public KeepR: RS := new RS("", 0);
  public KeepS: string := "";
  public constructor() end constructor;
end Sink;

public class Program
  public static method Mk(s: string, out r: RS, bad: bool)
    if bad then throw new ArgumentException("bad"); end;
    r := new RS(s, 2);
  end Mk;

  public static method Put(s: string, bad: bool, k: Sink): int
    var ok := 0;
    try
      Mk(s, out var r, bad);
      k.KeepR := r;
      ok := 1;
    catch
      ArgumentException => do ok := 0; end
    end try;
    return ok;
  end Put;

  public static method Main(): int
    using var k := new Sink();
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Put("p" + i.ToString(), i mod 3 = 0, k);
    end for;
    Console.WriteLine((t + k.KeepR.s.Length).ToString());
    return 0;
  end Main;
end Program;
