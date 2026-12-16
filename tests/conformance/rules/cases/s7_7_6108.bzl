//! case: s7_7_6108
//! doc: spec
//! section: 7.7
//! title: an owned call result joined by null ?? is discharged exactly once
//! rule: `owned ?? owned` is owned (the chosen value is discharged once)
//! cites: 7.7, 28.3
//! expect: run
//! output: 3
//!   1
//! notes: Pins #9575 chain-call result ownership: the null literal arm absorbs to the owned arm
//!   (K7.5).
module Conf;
public class W
  public static Drops: int := 0;
  public V: int := 3;
  destructor
    W.Drops := W.Drops + 1;
  end destructor;
end W;
public class C
  public static method Make(): () -> owned W
    return lambda(): W => new W();
  end Make;
end C;
public class Program
  public static method Main()
    var n := 0;
    if n = 0 then
      using var r := null ?? C.Make()();
      Console.WriteLine(r.V);
    end if;
    Console.WriteLine(W.Drops);
  end Main;
end Program;
