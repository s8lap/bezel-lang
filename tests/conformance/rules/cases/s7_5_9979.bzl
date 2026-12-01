//! case: s7_5_9979
//! doc: spec
//! section: 7.5
//! title: a ?. read of an empty CauseChain yields a non-null empty array, a null receiver yields null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 31.4
//! expect: run
//! output: False
//!   0
//!   True
//! issue: 10000
//! notes: Harvested from the #10000 review (rev-m20m26m28, probe admit_empty_chain_ops). CauseChain is
//!   "empty when no cause" (31.4), an ordinary empty Array<ExceptionInfo> and not a null reference, so
//!   `c?.CauseChain` on a present receiver performs the access and yields the empty array, which is
//!   not null; only an absent receiver yields null. Before the fix the empty chain read through `?.`
//!   as null.
module Conf;
// trace: c is non-null, so the access is performed and yields the (empty) CauseChain; `b is null` is
// trace: False; b.Count is 0. For n = null the access does not occur: the result is null and
// trace: `z is null` is True

public class Program
  public static method Main()
    using var c := new Exception("boom");
    var b := c?.CauseChain;
    Console.WriteLine(b is null);
    if b is null then
      Console.WriteLine(-1);
    else
      Console.WriteLine(b.Count);
    end if;
    var n: Exception? := null;
    var z := n?.CauseChain;
    Console.WriteLine(z is null);
  end Main;
end Program;
