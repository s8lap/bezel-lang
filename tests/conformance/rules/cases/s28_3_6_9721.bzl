//! case: s28_3_6_9721
//! doc: spec
//! section: 28.3.6
//! title: an owned query local returned under an unmarked IEnumerable return is admitted
//! rule: an owned frame local or `owned` parameter
//! cites: 28.3.6, 28.3.5, 29.4
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe m1, simplified to return the bound
//!   query local itself). A query bound to a local is an owned frame local, which clause 5 lists
//!   among the sources an owned return admits. [3, 1, 4] filtered by x > 1 leaves 2 elements.
module Conf;

public class Program
  public static method F(xs: Array<int>): IEnumerable<int>
    var q := xs.Where(lambda(x) => x > 1);
    return q;
  end F;

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [3, 1, 4];
      if F(xs).Count() <> 2 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
