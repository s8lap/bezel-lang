//! case: s4_6_9902
//! doc: spec
//! section: 4.6
//! title: a generic record local holding a string passed by value to a callee that keeps nothing
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 9.7, 28.9
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe rows/row1 (the issue
//!   repro)). A generic record holding a runtime string (`string` is runtime-managed, spec 4.6):
//!   the single reference is released exactly once, never while a record still names it. Printed
//!   total and no crash only. Take ignores its argument and returns 1: 200.
module Conf;

public record Box<T>(V: T, K: int)
  public method Key(): int => K;
end Box;
public class Program
  private static method Take(o: Box<string>): int => 1;   // the callee ignores `o`
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      var s := "v" + i.ToString();
      var b := new Box<string>(s, 100);
      total := total + Take(b);
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
