//! case: s7_5_9980
//! doc: spec
//! section: 7.5
//! title: a ?. read of a non-empty CauseChain yields the array with one entry per cause
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 31.4
//! expect: run
//! output: 1
//!   inner
//! issue: 10000
//! notes: Harvested from the #10000 review (rev-m20m26m28, probe admit_exception_chain_matrix).
//!   Companion of s7_5_9979: with a cause, the `(message, cause)` constructor copies the cause into the
//!   new exception's CauseChain (31.4), so the `?.` read of a present receiver is that one-entry array.
module Conf;
// trace: outer was built with cause inner, so outer.CauseChain has exactly one entry whose Message is
// trace: "inner"; `outer?.CauseChain` performs the access (outer is non-null) and yields it

public class Program
  public static method Main()
    using var inner := new Exception("inner");
    using var outer := new Exception("outer", inner);
    var ch := outer?.CauseChain;
    if ch is null then
      Console.WriteLine(-1);
    else
      Console.WriteLine(ch.Count);
      Console.WriteLine(ch[0].Message);
    end if;
  end Main;
end Program;
