//! case: s4_6_9905
//! doc: spec
//! section: 4.6
//! title: one string borrowed by two generic records is read through both and released once
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 9.7
//! expect: run
//! stdout: 41380
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe
//!   q13_two_records_one_string). A generic record holding a runtime string (`string` is
//!   runtime-managed, spec 4.6): the single reference is released exactly once, never while a
//!   record still names it. Printed total and no crash only. Per i: Take(b) = i, Take(c) = i + 1,
//!   plus both V lengths (1+digits each): 2i + 1 + 2(1+d); the total is 41380.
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
      var c := new Box<string>(s, i + 1);
      t := t + Take(b) + Take(c) + b.V.Length + c.V.Length;
      i := i + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
