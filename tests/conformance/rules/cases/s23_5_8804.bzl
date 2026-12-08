//! case: s23_5_8804
//! doc: spec
//! section: 23.5
//! title: interface properties of a class type and of a copyable inline array
//!   are admitted
//! rule: Properties and indexers whose declared type is a move-only value
//!   type (an owning inline array or an owning-classified choice,
//! cites: 23.5, 15.3
//! expect: accept
//! issue: 8955
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   acc_prop_class_and_array).
module Conf;
// trace: 23.5 refuses only properties whose declared type is move-only. [2]int is a copyable inline array and Res is a class, neither move-only, so both properties are admitted.

public class Res
  public constructor()
  end constructor;
end Res;

public interface IHold
  property A: [2]int;
  property D: Res;
end IHold;
