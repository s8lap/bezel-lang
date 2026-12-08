//! case: s23_5_8803
//! doc: spec
//! section: 23.5
//! title: an interface indexer whose element type is an owning inline array
//!   is rejected
//! rule: Properties and indexers whose declared type is a move-only value
//!   type (an owning inline array or an owning-classified choice,
//! cites: 23.5, 15.3
//! expect: reject
//! diagnostic: move-only
//! issue: 8955
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   rej_indexer_owning_array).
module Conf;
// trace: [2 owned]Res is an owning inline array, a move-only value type (15.3). An indexer whose declared type is such a type is not admitted (23.5), so the indexer is rejected at its declaration.

public class Res
  public constructor()
  end constructor;
end Res;

public interface IHold
  property [i: int]: [2 owned]Res;
end IHold;
