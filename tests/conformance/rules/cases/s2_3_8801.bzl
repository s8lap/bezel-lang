//! case: s2_3_8801
//! doc: spec
//! section: 2.3
//! title: a type parameter named FrozenArray shadows the built-in, so its
//!   constrained indexer is writable
//! rule: every other always-available name may be shadowed by local
//!   declarations under the normal name-resolution rules
//! cites: 2.3, 2.7, 23.4
//! expect: accept
//! issue: 9282
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   acc_tp_named_frozenarray).
module Conf;
// trace: FrozenArray is not among the names that cannot be shadowed (2.3), and the method type parameter is found first by 2.7 rule 1. So x[0] resolves against the bound IBox, whose indexer is settable, and the write is admitted.

public interface IBox
  property [i: int]: int;
end IBox;

public class Program
  public static method Put<FrozenArray>(x: FrozenArray): int where FrozenArray: IBox
    x[0] := 5;
    return 0;
  end Put;
end Program;
