//! case: s28_9_9993
//! doc: spec
//! section: 28.9
//! title: a function value given back by Dictionary<int, Object>.Remove leaves the original holder callable
//! rule: Runtime management governs the *function value itself* — the heap-allocated closure object that backs it
//! cites: 28.9, 9.7, 27.1
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9543 frozen-tests review (rev-c02-9543-tests2, control ctl_dict_obj_remove_borrowed_keeps_holder_callable),
//!   GREEN on r30-c1. A function value is runtime-managed (spec 28.9): its closure object is not disposed by
//!   Remove, and the holder `h.cb` still names a live function value, so `h.cb()` returns k + 1 on every pass.
//!   Over 200 passes the sum of k + 1 is 20100. The program reaches the sink with a fresh `H` per pass; a
//!   fix that releases the closure object once too often on the give-back path would crash or print
//!   garbage here (a use-after-free is not a leak, so the stdout check can see it).
module Conf;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Fill(s: Dictionary<int, Object>, k: int): int
    var h := new H(k);
    s.Add(0, h.cb);
    if s.Remove(0) then end if;
    return h.cb();
  end Fill;
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      t := t + Program.Fill(s, i);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
