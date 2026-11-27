//! case: s27_5_9932
//! doc: spec
//! section: 27.5
//! title: closures capturing a record parameter and stored into a caller's array stay callable, 200x
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9373 review (r43-rev-m217-9373, probe e1_escape_array). Use adds a
//!   closure capturing fe to a caller-owned array on each pass, so the closures outlive the loop. The
//!   captured variable is in a heap closure object, so reading it through each stored closure still
//!   gives 2: three closures per call, 6 per call, 1200 over 200 calls.
module Conf;

public class Program
  public static method Use(fe: DictionaryEntry<int, string>, n: int, sink: Array<() -> int>): int
    for var i in 0 ..< n do
      sink.Add(lambda() => fe.Value.Length);
    end for;
    return n;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<int, string>();
      d.Add(7, "zz");
      var fe := d.First();
      var sink := new Array<() -> int>();
      Use(fe, 3, sink);
      for var k in 0 ..< 3 do total := total + sink[k](); end for;
    end for;
    Console.WriteLine($"{total}");
  end Main;
end Program;
