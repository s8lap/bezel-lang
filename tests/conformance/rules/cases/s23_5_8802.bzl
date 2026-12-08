//! case: s23_5_8802
//! doc: spec
//! section: 23.5
//! title: an interface property of the nullable spelling of an owning choice
//!   is rejected
//! rule: Properties and indexers whose declared type is a move-only value
//!   type (an owning inline array or an owning-classified choice,
//! cites: 23.5, 15.3
//! expect: reject
//! diagnostic: move-only
//! issue: 8955
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   rej_prop_nullable_oc).
module Conf;
// trace: An owning choice stays move-only when nullable (OC? holds an OC or null, 15.3), so a property of declared type OC? is not admitted (23.5) and is rejected at its declaration.

public class Res
  public constructor()
  end constructor;
end Res;

public choice OC
  Text(owned r: Res),
  Empty;
end OC;

public interface IHold
  property P: OC?;
end IHold;
