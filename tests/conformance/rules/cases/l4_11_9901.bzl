//! case: l4_11_9901
//! doc: stdlib
//! section: 4.11
//! title: Queue<int>.Contains of an enqueued int is true
//! rule: The members that compare an argument with stored elements by `Equals` are
//!   the equality search
//! cites: 4, 4.11
//! expect: run
//! stdout: 200
//! issue: 10733
//! notes: Non-function element slot beside s27_7_1_9941; an int equals itself (§8.3
//!   Primitive: value comparison).
module M;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := new Queue<int>();
      q.Enqueue(i);
      var b := q.Contains(i);
      if b then t := t + 1; end if;
      q.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
