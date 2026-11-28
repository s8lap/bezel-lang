//! case: s28_3_6_9722
//! doc: spec
//! section: 28.3.6
//! title: an async iterator over an Array parameter satisfies the callee-side admission by construction
//! rule: an `async` or iterator body satisfies this by construction
//! cites: 28.3.6, 29.1
//! expect: run
//! stdout: 8
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe m4). An async iterator over a
//!   parameter, consumed with `await for`: 3 + 1 + 4 = 8.
module Conf;

public class Program
  public static async method Gen(xs: Array<int>): IAsyncEnumerable<int>
    for var v in xs do yield return v; end for;
  end Gen;

  public static async method Main(): Task<int>
    var xs: Array<int> := [3, 1, 4];
    var t := 0;
    await for var v in Gen(xs) do t += v; end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
