//! case: s28_3_6_9718
//! doc: spec
//! section: 28.3.6
//! title: an iterator body over an IEnumerable parameter satisfies the callee-side admission by
//!   construction
//! rule: an `async` or iterator body satisfies this by construction
//! cites: 28.3.6, 29.1
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe s2). Iter reads its parameter inside
//!   an iterator body and returns nothing but its own frame. Expected: each pass sums
//!   (3+1)+(1+1)+(4+1) = 11, so the wrong-answer counter stays 0.
module Conf;

public class Program
  public static method Iter(seq: IEnumerable<int>): IEnumerable<int>
    for var v in seq do yield return v + 1; end for;
  end Iter;

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [3, 1, 4];
      var t := 0;
      for var v in Iter(xs) do t += v; end for;
      if t <> 11 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
