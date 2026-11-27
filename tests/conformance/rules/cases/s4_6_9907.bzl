//! case: s4_6_9907
//! doc: spec
//! section: 4.6
//! title: a generic record built over a string and returned from a helper keeps the string alive
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 28.9
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe q03_return_record
//!   (over-release guard)). A generic record holding a runtime string (`string` is runtime-managed,
//!   spec 4.6): the single reference is released exactly once, never while a record still names it.
//!   Printed total and no crash only. The string local dies with Make's scope but the returned
//!   record still reads it: total length 690.
module Conf;

public record Box<T>(V: T, K: int);
public class Program
  private static method Make(n: int): Box<string>
    var s := "v" + n.ToString();
    var b := new Box<string>(s, n);
    return b;
  end Make;
  public static method Main()
    var i := 0;
    var t := 0;
    while i < 200 do
      var b := Make(i);
      t := t + b.V.Length;
      i := i + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
