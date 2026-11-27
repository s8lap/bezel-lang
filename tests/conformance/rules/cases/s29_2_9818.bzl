//! case: s29_2_9818
//! doc: spec
//! section: 29.2
//! title: the iteration variable of `await for` over a borrowing async source is a borrow and
//!   cannot be moved
//! rule: is a borrow of the enumerator's owned slot, valid until the iteration body completes
//!   one full pass and `MoveNext` is called again.
//! cites: 29.2, 28.3.7, 28.3
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). The review's f01 probe.
//!   A fresh `new` yielded from a borrowing iterator is legal (29.2, the yield
//!   subsection), so the only error is `move x`. Accepting twin: s29_2_9819.
module Conf;
import System;
import System.Threading.Tasks;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program
  public static async method AGen(): IAsyncEnumerable<Res>
    yield return new Res(1);
    yield return new Res(2);
  end AGen;

  public static async method Main(): Task<int>
    var s := 0;
    await for var x in AGen() do
      var y := move x;
      s := s + y.V;
    end for;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
