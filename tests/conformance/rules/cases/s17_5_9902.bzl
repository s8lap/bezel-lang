//! case: s17_5_9902
//! doc: spec
//! section: 17.5
//! title: i in l over a LinkedList<int> holding i is true
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 8.3
//! expect: run
//! stdout: 200
//! issue: 10732
//! notes: Non-function element slot beside s17_5_9901: a value element equals itself.
module M;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var l := new LinkedList<int>();
      _ := l.AddLast(i);
      var b := i in l;
      if b then t := t + 1; end if;
      l.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
