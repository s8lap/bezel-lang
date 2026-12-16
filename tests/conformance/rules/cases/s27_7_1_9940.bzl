//! case: s27_7_1_9940
//! doc: spec
//! section: 27.7.1
//! title: Array<Fn>.Contains of a separately constructed lambda is false
//! rule: A lambda (closure) value equals only itself — reference equality on the
//!   closure instance.
//! cites: 27.7.1, 17.5
//! expect: run
//! stdout: 0
//! issue: 10733
//! notes: Each iteration adds one lambda and asks Contains of a DIFFERENT lambda with
//!   identical source text: a lambda equals only itself, so the answer is false
//!   every time and the total is 0. Admitting control for the #10733 Queue/Stack
//!   fix (Array was never affected).
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := new Array<Fn>();
      a.Add(lambda() => i);
      var b := a.Contains(lambda() => i);
      if b then t := t + 1; end if;
      a.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
