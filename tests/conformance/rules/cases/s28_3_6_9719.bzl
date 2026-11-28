//! case: s28_3_6_9719
//! doc: spec
//! section: 28.3.6
//! title: a forwarded iterator call returned under an unmarked IEnumerable return is admitted
//! rule: a forwarded mint-announcing call result
//! cites: 28.3.6, 28.3.5, 29.1
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe s3). Fwd returns the call result of
//!   Iter, a minting call, forwarded under the same mint-announcing head; the parameter is consumed
//!   inside Iter's frame, not returned. Same arithmetic as s28_3_6_9718 (11 per pass).
module Conf;

public class Program
  public static method Iter(seq: IEnumerable<int>): IEnumerable<int>
    for var v in seq do yield return v + 1; end for;
  end Iter;

  public static method Fwd(seq: IEnumerable<int>): IEnumerable<int> => Iter(seq);

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [3, 1, 4];
      var t := 0;
      for var v in Fwd(xs) do t += v; end for;
      if t <> 11 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
