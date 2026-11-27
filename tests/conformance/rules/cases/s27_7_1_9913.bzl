//! case: s27_7_1_9913
//! doc: spec
//! section: 27.7.1
//! title: an awaited closure from a getter compares equal to the field it returns, on either side of =,
//!   200x
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1, 30.2, 28.9
//! expect: run
//! stdout: total=400
//! notes: Harvested from the #9526 review (r43-rev-m224-9526, probe b01). GetF is async and returns the
//!   closure stored in the field f, so the awaited value is that same closure instance and equals o.f
//!   whichever operand the await is on: two true comparisons per iteration, 400 over 200 iterations.
//!   The field still holds a callable closure afterwards.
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
      if (await o.GetF()) = o.f then t := t + 1; end if;
      if o.f = (await o.GetF()) then t := t + 1; end if;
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
