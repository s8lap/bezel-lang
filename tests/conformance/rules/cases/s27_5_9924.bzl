//! case: s27_5_9924
//! doc: spec
//! section: 27.5
//! title: a DictionaryEntry returned by a lambda before the captured local is reassigned stays valid, 200x
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 1000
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
      const g := lambda() => fe;
      const e2 := g();
      fe := d.Last();
      t := t + e2.Key.Length + fe.Key.Length;
    end for;
    Console.WriteLine($"{t}");
  end Main;
end Program;
