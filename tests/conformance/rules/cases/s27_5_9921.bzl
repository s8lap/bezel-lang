//! case: s27_5_9921
//! doc: spec
//! section: 27.5
//! title: a DictionaryEntry local reassigned across if/else arms and a for loop with a capturing lambda, 200x
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 6800
//! issue: 9372
module Conf;

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d.Add("xy", 9);
      d.Add("abc", 4);
      var fe := d.First();
      const g := lambda() => fe.Key.Length + fe.Value;
      if i mod 2 = 0 then fe := d.Last(); else fe := d.First(); end;
      for var j in 0 ..< 3 do
        fe := d.Last();
        t := t + g();
        fe := d.First();
      end for;
      t := t + g() + fe.Key.Length;
    end for;
    Console.WriteLine($"{t}");
  end Main;
end Program;
