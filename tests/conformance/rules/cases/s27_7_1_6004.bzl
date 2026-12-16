//! case: s27_7_1_6004
//! doc: spec
//! section: 27.7.1
//! title: a second closure added with Dictionary.TryAdd is a different key and both entries are held
//! rule: A lambda (closure) value equals only itself — reference equality on the closure instance.
//! cites: 4.10, 28.9, 28.3
//! expect: run
//! stdout: 22200
//! notes: Harvested from the #10670 review (rev-m181-m182, probe s28_9_10670_b, rewritten). The admitting twin of
//!   s27_7_1_6003: the compared KEY position does store when the key is a different closure.
module Conf;
// trace: Per iteration: d maps f to 1. g is a separately constructed closure, so TryAdd(g, 2) adds it, true: +100.
// d.Count = 2 and d[g] = 2: +4. f is reassigned; f() = 7: +7. Total 111 per iteration * 200 = 22200.

type Fn := () -> int;

public class Program
  public static method Mk(n: int): Fn
    return lambda() => n;
  end Mk;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var f := Mk(i);
      using var d := new Dictionary<Object, int>();
      d.Add(f, 1);
      var g := Mk(i + 1);
      if d.TryAdd(g, 2) then
        total := total + 100;
      end if;
      total := total + d.Count + d[g];
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
