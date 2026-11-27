//! case: s27_5_9930
//! doc: spec
//! section: 27.5
//! title: a closure capturing a record parameter, built in a loop body, two closures per pass, 200x
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 8000
//! notes: Harvested from the #9373 review (r43-rev-m217-9373, probe n1_twice). Use takes the entry fe
//!   by parameter and, on each of three loop passes, builds two closures that capture it. A captured
//!   variable lives in a heap closure object and is read through it, so every call sees fe: g() is 2
//!   and h() is 7 + 2 = 9, 11 per pass, 33 for three passes, plus the key 7 on return: 40 per call and
//!   8000 over 200 calls.
module Conf;

public class Program
  public static method Use(fe: DictionaryEntry<int, string>, n: int): int
    var t := 0;
    for var i in 0 ..< n do
      var g := lambda() => fe.Value.Length;
      var h := lambda() => fe.Key + fe.Value.Length;
      t := t + g() + h();
    end for;
    return t + fe.Key;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<int, string>();
      d.Add(7, "zz");
      var fe := d.First();
      total := total + Use(fe, 3);
    end for;
    Console.WriteLine($"{total}");
  end Main;
end Program;
