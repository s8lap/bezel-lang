//! case: s17_5_9901
//! doc: spec
//! section: 17.5
//! title: c in l over a LinkedList<Fn> holding c is true
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 27.7.1
//! expect: run
//! stdout: 200
//! issue: 10732
//! notes: The in operator is Contains (§17.5) and a lambda equals only itself
//!   (§27.7.1), so the HIT answers true in every one of the 200 iterations.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var l := new LinkedList<Fn>();
      var c := lambda() => i;
      _ := l.AddLast(c);
      var b := c in l;
      if b then t := t + 1; end if;
      l.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
