//! case: s27_7_1_9914
//! doc: spec
//! section: 27.7.1
//! title: an awaited fresh closure compares unequal to a local lambda on either side, and <> is true,
//!   200x
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1, 30.2, 28.9
//! expect: run
//! stdout: total=200
//! notes: Harvested from the #9526 review (r43-rev-m224-9526, probe b02). Each GetCap call builds a new
//!   lambda and returns it, so the awaited value is a different closure from the local g, and a lambda
//!   equals only itself: the two = comparisons are false and the <> comparison is true, one count per
//!   iteration, 200 in all.
module Conf;

import System.Threading.Tasks;

public class H
  public f: () -> int := lambda() => 7;

  public async method GetF(): Task<() -> int>
    return this.f;
  end GetF;

  public async method GetCap(): Task<() -> int>
    var h := lambda() => 11;
    return h;
  end GetCap;

  public async method Boom(): Task<() -> int>
    throw new Exception("boom");
  end Boom;
end H;

public class C
  public static async method MkA(): Task<() -> int>
    return lambda() => 7;
  end MkA;

  public static async method Run(): Task<int>
    var t := 0;
    var o := new H();
    var g := lambda() => 7;
    var i := 0;
    while i < 200 do
      if (await o.GetCap()) = g then t := t + 1; end if;
      if g = (await o.GetCap()) then t := t + 1; end if;
      if (await o.GetCap()) <> g then t := t + 1; end if;
      i := i + 1;
    end while;
    return t;
  end Run;

  public static async method Main(): Task<int>
    var total := await C.Run();
    Console.WriteLine("total=" + total.ToString());
    return 0;
  end Main;
end C;
