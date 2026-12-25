//! case: s30_5_7044
//! doc: spec
//! section: 30.5
//! title: a Pattern B await as an operand of a larger expression is refused
//! rule: For a `OwningTask<T>` not awaited in an owned-consuming context — a bare
//!   expression-statement `await t;`, whose minted result would be dropped silently,
//!   or an await in a non-owned-consuming expression position (a non-`owned` argument,
//!   an operand of a larger expression) — the await is a compile error.
//! cites: 30.5
//! expect: reject
//! diagnostic: must appear in an owned-consuming context
//! notes: Harvested from the #11443 review's corpus-candidates
//!   (s30_5_11443_local_owning_task_bare_await's sibling position). The await
//!   here is an operand of a larger expression, not a bare statement, and an
//!   operand is not an owned-consuming position: the ownership-transferring
//!   result would be dropped without disposal. The local bare-statement
//!   position is s30_5_0015; the imported one is s30_5_7013.
module Conf;
import System;
import System.Threading.Tasks;
public class C
  public N: int := 1;
end C;
public class Bx
  private owned _t: OwningTask<C> := Task.FromOwnedResult<C>(new C());
  public property Value: OwningTask<C> => this._t;
end Bx;
public class Program
  public static async method Main(): Task<int>
    using var b := new Bx();
    var n := 1 + (await b.Value).N;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
