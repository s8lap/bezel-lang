//! case: s4_6_9906
//! doc: spec
//! section: 4.6
//! title: a generic record string local is released on the exception path of a caught throw
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 28.9
//! expect: run
//! stdout: 100
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe q22_try_throw). A
//!   generic record holding a runtime string (`string` is runtime-managed, spec 4.6): the single
//!   reference is released exactly once, never while a record still names it. Printed total and no
//!   crash only. Boom throws when K is even (caught) and returns 1 when odd: 100.
module Conf;

public record Box<T>(V: T, K: int);
public class Program
  private static method Boom(o: Box<string>): int
    if o.K mod 2 = 0 then throw new Exception("x"); end;
    return 1;
  end Boom;
  public static method Main()
    var i := 0;
    var t := 0;
    while i < 200 do
      var s := "v" + i.ToString();
      var b := new Box<string>(s, i);
      try
        t := t + Boom(b);
      catch
        var e: Exception => Console.Write(""),
      end try;
      i := i + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
