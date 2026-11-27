//! case: s27_5_9933
//! doc: spec
//! section: 27.5
//! title: one loop closure called locally and also stored for the caller, both reads correct, 200x
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9373 review (r43-rev-m217-9373, probe e4_mixed). Each pass builds a
//!   closure over fe and calls it; on the second pass the same closure is also added to the caller's
//!   array. The local calls give 2 per pass (6 in all) and the stored closure, called after Use
//!   returns, gives 2 more: 8 per call, 1600 over 200 calls.
module Conf;

public class Program
  public static method Use(fe: DictionaryEntry<int, string>, n: int, sink: Array<() -> int>): int
    var t := 0;
    for var i in 0 ..< n do
      var g := lambda() => fe.Value.Length;
      t := t + g();
      if i = 1 then sink.Add(g); end if;
    end for;
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<int, string>();
      d.Add(7, "zz");
      var fe := d.First();
      var sink := new Array<() -> int>();
      total := total + Use(fe, 3, sink);
      total := total + sink[0]();
    end for;
    Console.WriteLine($"{total}");
  end Main;
end Program;
