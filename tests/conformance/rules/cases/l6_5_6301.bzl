//! case: l6_5_6301
//! doc: stdlib
//! section: 6.5
//! title: a capture-bearing handler is refused at a constrained generic receiver
//! rule: Every subscribe position of the pair (`Subscribe` on the interface and the class, `Add`, and the `+=` desugaring, spec §17.2) admits only capture-free handlers — a non-capturing lambda or a static method reference — as a stdlib-stated entry in spec §40.1's capture-free register (`Domain.Spawn`'s admission), keyed on the resolved callee: the check applies wherever a call resolves to a subscribe position declared on the pair, a constrained generic receiver included.
//! cites: 6.5, 28.14
//! expect: reject
//! diagnostic: must be capture-free
//! notes: r49-11309-final corpus-candidates/sev_bound_captures.bzl.
//!   The call resolves to a subscribe position declared on the pair -- `ISharedEvent<int>`'s `Subscribe` -- reached through a constrained generic receiver, and the handler captures `k`, so the capture-free admission refuses it.

module Conf;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Sub<E>(e: E, k: int): owned Subscription where E: ISharedEvent<int>
    return e.Subscribe(lambda(x) => Console.WriteLine($"got {x + k - 1}"));
  end Sub;
  public static method Main()
    using var src := new SharedEventSource<int>();
    using var s := Sub(src, 1);
    src.Raise(7);
    return 0;
  end Main;
end Program;
