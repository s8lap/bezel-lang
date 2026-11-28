//! case: s28_3_11_9304
//! doc: spec
//! section: 28.3.11
//! title: in an async body, ?. calls with await arguments produce and dispose a source per evaluated call only
//! rule: and a temporary whose producing subexpression never ran was never produced
//! cites: 7.5, 28.3.11, 29.11
//! expect: run
//! output: 7080 h=60
//!   live=0 made=240
//! notes: Harvested from the #9856 review (r43-rev-c279-9856, probe p16_async_await_later_arg). TSource is an
//!   imported user IEnumerable<int> class whose destructor decrements TSource.live and whose constructor
//!   bumps live and made; Lib.Box's methods take plain (borrowed) IEnumerable<int> formals. Work runs 60
//!   iterations with a non-null a and a null b. Per iteration: a?.Mix(await One(), src) = 1 + 4 = 5 (one
//!   source); a?.Two(src, src) = 8 (two); b?.Mix(await One(), src) = 100 (the await and the source are
//!   skipped); a second a?.Mix = 5 (one); a?.Mix(await Boom(), src) throws at the await before its second
//!   argument runs: caught (h + 1), no source. 118 per iteration: 7080; made 4 per iteration: 240; h =
//!   60; live = 0. The base failure is a segmentation fault inside the imported callee.
module Conf;
import Lib;

public class Program
  public static h: int := 0;

  public static async method One(): Task<int>
    await Task.Delay(1);
    return 1;
  end One;

  public static async method Boom(): Task<int>
    await Task.Delay(1);
    throw new InvalidOperationException("b");
  end Boom;

  public static method Hit()
    h := h + 1;
  end Hit;

  public static async method Work(a: Box?, b: Box?): Task<int>
    var n := 0;
    for var i in 0 ..< 60 do
      var r1 := a?.Mix(await Program.One(), new TSource()) ?? 0;
      var r2 := a?.Two(new TSource(), new TSource()) ?? 0;
      var r3 := b?.Mix(await Program.One(), new TSource()) ?? 100;
      var r4 := a?.Mix(await Program.One(), new TSource()) ?? 0;
      n := n + r1 + r2 + r3 + r4;
      try
        var r5 := a?.Mix(await Program.Boom(), new TSource()) ?? 0;
        n := n + r5;
      catch
        InvalidOperationException => Hit(),
      end try;
    end for;
    return n;
  end Work;

  public static method Main(): int
    using var keep := new Box();
    using var t := Program.Work(keep, null);
    Console.WriteLine(t.Result.ToString() + " h=" + h.ToString());
    Console.WriteLine("live=" + TSource.live.ToString() + " made=" + TSource.made.ToString());
    return 0;
  end Main;
end Program;
