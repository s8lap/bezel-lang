//! case: s27_5_9922
//! doc: spec
//! section: 27.5
//! title: a DictionaryEntry local reassigned in a while loop with break and continue, 200x
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 3600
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
      var n := 0;
      while true do
        n := n + 1;
        fe := d.Last();
        if n > 2 then break; end;
        fe := d.First();
        if n = 1 then continue; end;
        t := t + g();
      end while;
      t := t + g();
    end for;
    Console.WriteLine($"{t}");
  end Main;
end Program;
