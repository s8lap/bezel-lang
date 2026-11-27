//! case: s27_7_1_9915
//! doc: spec
//! section: 27.7.1
//! title: two awaited operands: one stored closure awaited on both sides is equal, fresh ones are not
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1, 30.2, 28.9
//! expect: run
//! stdout: total=400
//! notes: Harvested from the #9526 review (r43-rev-m224-9526, probe b03). Both awaits of GetF produce
//!   the one closure stored in f, so = is true; GetCap and MkA each build a fresh lambda, so <> is
//!   true. Two counts per iteration, 400 over 200 iterations.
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
    var i := 0;
    while i < 200 do
      if (await o.GetF()) = (await o.GetF()) then t := t + 1; end if;
      if (await o.GetCap()) <> (await C.MkA()) then t := t + 1; end if;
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
