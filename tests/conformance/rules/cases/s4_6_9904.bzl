//! case: s4_6_9904
//! doc: spec
//! section: 4.6
//! title: a generic record string local released on the `continue` path and the fall-through path alike
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 28.9
//! expect: run
//! stdout: 13333
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe q12_early_continue). A
//!   generic record holding a runtime string (`string` is runtime-managed, spec 4.6): the single
//!   reference is released exactly once, never while a record still names it. Printed total and no
//!   crash only. The body increments i, then skips the Take when the new i is a multiple of 3; Take
//!   returns the old i. Sum of i over 0..199 with (i+1) mod 3 <> 0: 13333.
module Conf;

public record Box<T>(V: T, K: int);
public class Program
  private static method Take(o: Box<string>): int => o.K;
  public static method Main()
    var i := 0;
    var t := 0;
    while i < 200 do
      var s := "v" + i.ToString();
      var b := new Box<string>(s, i);
      i := i + 1;
      if i mod 3 = 0 then continue; end;
      t := t + Take(b);
    end;
    Console.WriteLine(t);
  end Main;
end Program;
