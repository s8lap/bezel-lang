//! case: s27_6_9904
//! doc: spec
//! section: 27.6
//! title: a bound method reference to a generic record's method outlives the record local
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy
//!   for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 9.1
//! expect: run
//! stdout: 8890
//! notes: Harvested from the #9442 review (r43-rev-m177-9442, b05_generic_record_scope). Box<int> is a generic
//!   record; n.Desc is bound to a copy of the record. Trace: Desc() is Name + "!", of length len(Mk(i)) + 1 =
//!   42 + d(i); over i = 0..199: 200 * 42 + 490 = 8890.
module Conf;

public record Box<T>(V: T, Name: string)
  public method Desc(): string => Name + "!";
end Box;

public class Program
  private static method Mk(i: int): string => "this-is-a-fairly-long-heap-string-number-" + i.ToString();

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var f: () -> string := lambda() => "";
      do
        var n := new Box<int>(3, Mk(i));
        f := n.Desc;
      end;
      total := total + f().Length;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
