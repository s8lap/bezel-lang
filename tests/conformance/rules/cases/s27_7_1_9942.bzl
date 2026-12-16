//! case: s27_7_1_9942
//! doc: spec
//! section: 27.7.1
//! title: Stack<Fn>.Contains of the very closure that was pushed is true
//! rule: A lambda (closure) value equals only itself — reference equality on the
//!   closure instance.
//! cites: 27.7.1, 4.11
//! expect: run
//! stdout: 200
//! issue: 10733
//! notes: Stack twin of s27_7_1_9941.
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := new Stack<Fn>();
      var c := lambda() => i;
      s.Push(c);
      var b := s.Contains(c);
      if b then t := t + 1; end if;
      s.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
