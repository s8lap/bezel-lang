//! case: s27_3_9823
//! doc: spec
//! section: 27.3
//! title: a lambda literal capturing a disposable local at a `() -> int?` indexer slot returns the capture
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 23.4
//! expect: run
//! stdout: 44850
//! notes: Harvested from the #9264 review (r43-rev-m137-9264, p9_closure_cap_ref). Each of 300 iterations binds a fresh `using var b` Box(k) and indexes with a closure over it; the closure returns `b.v` converted to int?, and the getter returns it, so the total is the sum of 0..299 = 44850. The closure is a capture-bearing function value at a call-bounded index slot, never stored.
module Conf;

public class Box
  public v: int := 0;

  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public class C
  public property this[f: () -> int?]: int
    get => do
      var s := f();
      if s <> null then
        return s!;
      end if;
      return -1;
    end;
  end;

  public constructor()
  end constructor;
end C;

public class Program
  public static method Main()
    using var c := new C();
    var tot := 0;
    for var k in 0..<300 do
      using var b := new Box(k);
      tot := tot + c[lambda() => b.v];
    end;
    Console.WriteLine(tot);
  end Main;
end Program;
