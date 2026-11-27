//! case: s27_6_9769
//! doc: spec
//! section: 27.6
//! title: a bound method reference that appends this to a collection runs over its own copy
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 1000
//! notes: Pins #9542 (fix 0042bfd84), reviewer probe q01: green before and after (same result as
//!   the call spelling), kept as the boundary of the fix.
module Conf;

public record N(Name: string, Age: int)
  public method Push(xs: Array<N>): ()
    xs.Add(this);
  end Push;
end N;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var xs := new Array<N>();
      do
        var n := new N("p" + (i + 1000).ToString(), 30);
        var g: (Array<N>) -> () := n.Push;
        g(xs);
      end;
      total := total + xs[0].Name.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
