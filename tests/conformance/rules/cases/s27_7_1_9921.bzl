//! case: s27_7_1_9921
//! doc: spec
//! section: 27.7.1
//! title: a generic identity call compared to its function-typed argument across an await still compares equal
//! rule: A reference that captures no receiver — a static method reference to `M`, or the extension-method reference to `M` that [§27.6](#sec-method-references) forms type-qualified, the receiver being the function's first parameter — equals every other such reference to `M`
//! cites: 27.7.1, 30.1, 28.9
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9578 review (r43-rev-m237-9578, p9_async). Same shape as s27_7_1_9920 inside an
//!   async method, with an await between the comparison and the later call of `r`. The local `r` references
//!   the static method P, so `Gen(r) = r` is true on every iteration: +1; after the await `r(1)` = 2: +2;
//!   3 per iteration, 200 iterations = 600.
module Conf;

import System.Threading;

public class Program
  static method P(x: int): int => x + 1;
  static method Gen<T>(f: T): T => f;

  static async method Run(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      var r: (int) -> int := P;
      if Gen(r) = r then t := t + 1; end if;
      await Task.Delay(0);
      t := t + r(1);
    end for;
    return t;
  end Run;

  public static async method Main(): Task
    var x := await Program.Run();
    Console.WriteLine(x);
  end Main;
end Program;
