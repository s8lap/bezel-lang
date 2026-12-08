//! case: s23_5_8801
//! doc: spec
//! section: 23.5
//! title: an interface property of an owning choice is rejected at its
//!   declaration
//! rule: Properties and indexers whose declared type is a move-only value
//!   type (an owning inline array or an owning-classified choice,
//! cites: 23.5, 15.3
//! expect: reject
//! diagnostic: move-only
//! issue: 8955
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   rej_iface_prop_oc).
module Conf;
// trace: OC has an owned payload, so it is an owning-classified choice, a move-only value type (15.3). A property whose declared type is such a type is not admitted (23.5), so P is rejected at its declaration.

public class Res
  public constructor()
  end constructor;
end Res;

public choice OC
  Text(owned r: Res),
  Empty;
end OC;

public interface IHold
  property P: OC;
end IHold;
