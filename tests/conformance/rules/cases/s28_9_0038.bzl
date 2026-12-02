//! case: s28_9_0038
//! doc: spec
//! section: 28.9
//! title: a null-initialised Fn? local assigned from a field is released correctly on a throw unwind
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 31
//! expect: run
//! output: 20100
//! notes: Harvested from rev-c49 (#10118): base-green control. Crash/lost-iteration-sensitive only; the release itself is leak-only and unobserved.
module Conf;
// trace: c = i >= 0 on every call, so Boom always throws before g!() runs, and the catch adds i + 1. The sum over i = 0..199 is 20100; the program must also reach the end of the loop, i.e. unwinding with g live neither crashes nor skips an iteration.
type Fn := () -> int;

public class H
  public cb: Fn;

  public constructor(k: int)
    this.cb := lambda() => k + 1;
  end constructor;
end H;

public class Program
  static method Boom(h: H, c: int): int
    var g: Fn? := null;
    g := h.cb;
    if c >= 0 then
      throw new InvalidOperationException("x");
    end if;
    return g!();
  end Boom;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      try
        t := t + Boom(hb, i);
      catch var e: InvalidOperationException =>
        t := t + i + 1;
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
