//! case: s27_6_9974
//! doc: spec
//! section: 27.6
//! title: a generic method reference formed at int returns its argument
//! rule: A method reference over a **generic method** — one declaring type parameters of its own — names
//!   its type arguments on the member name
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 19900
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, r6_int). A value-type instantiation; there
//!   is nothing to release. Sum of 0..199 is 19900. A control.
module Conf;

public class Program
  public static method Id<T>(p: T): T
    return p;
  end Id;
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var ix: (int) -> int := Program.Id<int>;
      t := t + ix(j);
    end;
    Console.WriteLine(t);
  end Main;
end Program;
