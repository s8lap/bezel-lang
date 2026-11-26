//! case: s27_6_9902
//! doc: spec
//! section: 27.6
//! title: bound method references to a record's method stored in an Array outlive the record local
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy
//!   for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 9.1
//! expect: run
//! stdout: 18580
//! notes: Harvested from the #9442 review (r43-rev-m177-9442, c03_array). Two references n.Desc are added to an
//!   Array of function values inside a do-block, and called after the record local's scope ended; each holds
//!   a copy of the record. Trace per iteration: Desc() is Name + ":" + "30", of length len(Mk(i)) + 3 = 44 +
//!   d(i); two calls, so 2 * (44 + d(i)); the digit counts over 0..199 sum to 490, so 200 * 88 + 2 * 490 =
//!   18580.
module Conf;

public record N(Name: string, Age: int)
  public method Desc(): string => $"{Name}:{Age}";
end N;

public class Program
  private static method Mk(i: int): string => "this-is-a-fairly-long-heap-string-number-" + i.ToString();

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var fs := new Array<() -> string>();
      do
        var n := new N(Mk(i), 30);
        fs.Add(n.Desc);
        fs.Add(n.Desc);
      end;
      for var f in fs do
        total := total + f().Length;
      end;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
