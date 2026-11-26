//! case: s27_5_9920
//! doc: spec
//! section: 27.5
//! title: a DictionaryEntry local with a captured Key, reassigned after a lambda read it, 200x
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 2800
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
      if i >= 0 then
        const g := lambda() => fe.Key.Length + fe.Value;
        t := t + g();
      end;
      fe := d.Last();
      t := t + fe.Key.Length;
    end for;
    Console.WriteLine($"{t}");
  end Main;
end Program;
