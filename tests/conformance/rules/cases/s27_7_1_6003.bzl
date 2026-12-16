//! case: s27_7_1_6003
//! doc: spec
//! section: 27.7.1
//! title: a closure as a Dictionary<Object, int> key is found, refused as a duplicate, removed, then absent
//! rule: A lambda (closure) value equals only itself — reference equality on the closure instance.
//! cites: 4.10, 28.9, 28.3
//! expect: run
//! stdout: 4400
//! notes: Harvested from the #10670 review (rev-m181-m182, probes s28_9_10670_b and _e, rewritten so every verdict is
//!   observed). The Dictionary twin of s27_7_1_6001, with the closure at the KEY position.
module Conf;
// trace: Per iteration: d maps f to 1. ContainsKey(f) is true: +1. TryAdd(f, 2): the key f is present (a closure equals
// itself), so false and no mutation: +0. Remove(f) removes the entry, true: +10. ContainsKey(f) is false: +0.
// Add(f, 3) inserts the key again: d.Count = 1 and d[f] = 3: +4. f is reassigned; f() = 7: +7. Total 1 + 10 + 4
// + 7 = 22 per iteration * 200 = 4400.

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
      if d.ContainsKey(f) then
        total := total + 1;
      end if;
      if d.TryAdd(f, 2) then
        total := total + 100;
      end if;
      if d.Remove(f) then
        total := total + 10;
      end if;
      if d.ContainsKey(f) then
        total := total + 1000;
      end if;
      d.Add(f, 3);
      total := total + d.Count + d[f];
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
