//! case: s27_7_1_9941
//! doc: spec
//! section: 27.7.1
//! title: Queue<Fn>.Contains of the very closure that was enqueued is true
//! rule: A lambda (closure) value equals only itself — reference equality on the
//!   closure instance.
//! cites: 27.7.1, 4.11
//! expect: run
//! stdout: 200
//! issue: 10733
//! notes: The closure value c is stored by reference and asked for again by the same
//!   reference: equal to itself, so each of the 200 iterations adds 1.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := new Queue<Fn>();
      var c := lambda() => i;
      q.Enqueue(c);
      var b := q.Contains(c);
      if b then t := t + 1; end if;
      q.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
