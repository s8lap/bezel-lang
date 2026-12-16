//! case: s27_7_1_6005
//! doc: spec
//! section: 27.7.1
//! title: a closure in a Set<Object> stays an element after its local is reassigned
//! rule: A lambda (closure) value equals only itself — reference equality on the closure instance.
//! cites: 4.10, 28.9, 28.3
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #10670 review (rev-m181-m182, probe s28_9_10670_c, rewritten). The store position:
//!   Set<Object>.Add keeps the closure, the local that named it is reassigned, and the set still holds exactly
//!   one element.
module Conf;
// trace: Per iteration: s holds the closure over i. f is reassigned to a new closure over 7, which is not the stored
// one, so Contains(f) is false: +0. s.Count = 1 and f() = 7: +8. Total 8 per iteration * 200 = 1600.

type Fn := () -> int;

public class Program
  public static method Mk(n: int): Fn
    return lambda() => n;
  end Mk;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var f := Mk(i);
      using var s := new Set<Object>();
      s.Add(f);
      f := Mk(7);
      if s.Contains(f) then
        total := total + 1000;
      end if;
      total := total + s.Count + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
