//! case: s27_7_1_9917
//! doc: spec
//! section: 27.7.1
//! title: an awaited fresh closure in a while condition differs from a local lambda each time, 200x
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1, 30.2, 28.9
//! expect: run
//! stdout: total=600
//! notes: Harvested from the #9526 review (r43-rev-m224-9526, probe b06). MkA builds a new lambda on
//!   every await, so the awaited value never equals g and the <> test holds; the loop body runs until k
//!   reaches 3. Each outer iteration adds 3: 600 over 200 iterations.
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
    var g := lambda() => 7;
    var i := 0;
    while i < 200 do
      var k := 0;
      while (await C.MkA()) <> g and k < 3 do k := k + 1; end while;
      t := t + k;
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
