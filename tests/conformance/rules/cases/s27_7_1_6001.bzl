//! case: s27_7_1_6001
//! doc: spec
//! section: 27.7.1
//! title: a closure in a Set<Object> is found, refused as a duplicate, removed and then absent
//! rule: A lambda (closure) value equals only itself — reference equality on the closure instance.
//! cites: 4.10, 28.9, 28.3
//! expect: run
//! stdout: 3800
//! notes: Harvested from the #10670 review (rev-m181-m182, probes s28_9_10670_c and _e, rewritten so each Set<Object>
//!   member's verdict is observed, not just that the program survives). The compare-only members (Contains,
//!   TryAdd on a duplicate, Remove) take no reference to the closure that outlives the call; the closure is
//!   reassigned and called afterwards.
module Conf;
// trace: Per iteration: s holds f. Contains(f): f equals only itself, so true: +1. s.Count = 1: +1. TryAdd(f): an equal
// element (f itself) is present, so false: +0. Remove(f) removes it, true: +10. Contains(f) after the removal:
// false: +0. f is then reassigned to a new closure over 7; f() = 7: +7. Total 19 per iteration * 200 = 3800.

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
      if s.Contains(f) then
        total := total + 1;
      end if;
      total := total + s.Count;
      if s.TryAdd(f) then
        total := total + 100;
      end if;
      if s.Remove(f) then
        total := total + 10;
      end if;
      if s.Contains(f) then
        total := total + 1000;
      end if;
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
