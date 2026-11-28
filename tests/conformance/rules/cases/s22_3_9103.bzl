//! case: s22_3_9103
//! doc: spec
//! section: 22.3
//! title: an out record assigned before a throw is not copied out, and later passes copy out normally
//! rule: on an exception exit the recipient is untouched
//! cites: 22.3, 22.4, 28.9
//! expect: run
//! stdout: 137
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r02_out_throw). Mk assigns its out
//!   parameter and then throws on every pass with i mod 3 = 0 (67 of the 200 passes: i = 0, 3, ...,
//!   198). The throwing passes copy nothing out and the handler resets ok to 0. The other 133 passes
//!   store the record; the last, i = 199, stores RS("p199", 2). The line is 133 + 4 = 137.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public KeepR: RS := new RS("", 0);
  public KeepS: string := "";
  public constructor() end constructor;
end Sink;

public class Program
  public static method Mk(s: string, out r: RS, bad: bool)
    r := new RS(s, 2);
    if bad then throw new ArgumentException("bad"); end;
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
