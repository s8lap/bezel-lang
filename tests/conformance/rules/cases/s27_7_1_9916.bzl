//! case: s27_7_1_9916
//! doc: spec
//! section: 27.7.1
//! title: an awaited closure next to a throwing awaited operand, on either side of =, is caught
//!   cleanly, 200x
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1, 30.2, 28.9
//! expect: run
//! stdout: total=400
//! notes: Harvested from the #9526 review (r43-rev-m224-9526, probes b04 and b05). In the first try the
//!   left operand is awaited and the right await throws; in the second the left await throws. Each of
//!   the 400 attempts is caught and counted, and the program then runs on normally: an exception
//!   propagating out of the operand does not leave a faulting or double-released closure behind.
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
      try
        if (await C.MkA()) = (await o.Boom()) then t := t + 1000; end if;
      catch
        Exception => do t := t + 1; end,
      end try;
      try
        if (await o.Boom()) = (await C.MkA()) then t := t + 1000; end if;
      catch
        Exception => do t := t + 1; end,
      end try;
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
