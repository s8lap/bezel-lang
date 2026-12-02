//! case: s28_9_0037
//! doc: spec
//! section: 28.9
//! title: a null-initialised Fn? local assigned a lambda, then a field read, stays callable
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3
//! expect: run
//! output: 20100
//! notes: Harvested from rev-c49 (#10118): base-green admitting control. A use-after-free on the overwrite would crash or change the sum; a leak is invisible to a corpus run row (leak-only shapes were not harvested).
module Conf;
// trace: A function value is a runtime-managed value held by reference: g := hb.cb makes g hold the closure hb.cb held at that moment (k + 1 = i + 1), and overwriting the field afterwards does not change what g holds. Each iteration adds i + 1; the sum over i = 0..199 is 200*201/2 = 20100.
type Fn := () -> int;

public class H
  public cb: Fn;

  public constructor(k: int)
    this.cb := lambda() => k + 1;
  end constructor;
end H;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      var g: Fn? := null;
      g := lambda() => 5;
      g := hb.cb;
      hb.cb := lambda() => 0;
      t := t + g!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
