//! case: s27_6_9768
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a choice value returns the choice's own string payload
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 35.2, 28.9
//! expect: run
//! stdout: 1000
//! notes: Pins #9542 (fix 0042bfd84), reviewer probe q14, a value-shaped copyable choice receiver:
//!   green before and after, kept as the boundary of the fix.
module Conf;

public choice C
  A(s: string),
  B;

  public method S(): string => (case this of A(var t) => t, _ => "b");
end C;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var keep := "z";
      do
        var c := C.A("p" + (i + 1000).ToString());
        var g: () -> string := c.S;
        keep := g();
      end;
      total := total + keep.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
