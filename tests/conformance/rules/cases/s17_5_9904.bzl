//! case: s17_5_9904
//! doc: spec
//! section: 17.5
//! title: "beta" in q over a Queue<string> is true by content
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 4.6
//! expect: run
//! stdout: 200
//! issue: 10732
//! notes: beta is present (+1), gamma absent (+0) per iteration.
module M;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := new Queue<string>();
      q.Enqueue("alpha");
      q.Enqueue("beta");
      var b := "beta" in q;
      if b then t := t + 1; end if;
      var c := "gamma" in q;
      if c then t := t + 1; end if;
      q.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
