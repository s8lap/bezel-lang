//! case: s27_5_9923
//! doc: spec
//! section: 27.5
//! title: a Key copied out of a DictionaryEntry local stays valid after the local is reassigned, 200x
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 4600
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
      const k := fe.Key;
      const g := lambda() => fe.Key.Length + fe.Value;
      t := t + g();
      fe := d.Last();
      t := t + k.Length + fe.Key.Length + g();
    end for;
    Console.WriteLine($"{t}");
  end Main;
end Program;
