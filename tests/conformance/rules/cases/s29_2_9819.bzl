//! case: s29_2_9819
//! doc: spec
//! section: 29.2
//! title: the iteration variable of `await for` over an owning async source is owned and can be
//!   moved
//! rule: async iterators producing owned resources (async pipelines such as
//!   `IOwningAsyncEnumerable<FileStream>`)
//! cites: 29.2, 28.3.7, 28.3
//! expect: run
//! stdout: 3
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). Accepting twin of
//!   s29_2_9818: the source is declared IOwningAsyncEnumerable<Res>. Trace: the iterator
//!   yields Res(1) and Res(2); each is moved into `y`; s is 3.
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
  public static async method AGen(): IOwningAsyncEnumerable<Res>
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
