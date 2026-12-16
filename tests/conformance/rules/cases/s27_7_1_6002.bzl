//! case: s27_7_1_6002
//! doc: spec
//! section: 27.7.1
//! title: a second closure added to a Set<Object> with TryAdd is a different element
//! rule: A lambda (closure) value equals only itself — reference equality on the closure instance.
//! cites: 4.10, 28.9, 28.3
//! expect: run
//! stdout: 21800
//! notes: Harvested from the #10670 review (rev-m181-m182, probe s28_9_10670_a, rewritten). The admitting twin of
//!   s27_7_1_6001: the compared position DOES store when the argument is a different closure, and the set then
//!   holds both.
module Conf;
// trace: Per iteration: s holds f. g is a separately constructed closure, so it does not equal f and TryAdd(g) adds it,
// true: +100. s.Count = 2: +2. Mk(i) evaluates the lambda anew: a third closure, separately constructed from f
// although it captures the same value, so equal to no element and Contains is false: +0. f is reassigned to a
// closure over 7; f() = 7: +7. Total 109 per iteration * 200 = 21800.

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
      var g := Mk(i + 1);
      if s.TryAdd(g) then
        total := total + 100;
      end if;
      total := total + s.Count;
      if s.Contains(Mk(i)) then
        total := total + 1000;
      end if;
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
