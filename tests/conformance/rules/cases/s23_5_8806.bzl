//! case: s23_5_8806
//! doc: spec
//! section: 23.5
//! title: a property of function type over an owning choice is admitted; a
//!   function type is not move-only
//! rule: Properties and indexers whose declared type is a move-only value
//!   type (an owning inline array or an owning-classified choice,
//! cites: 23.5, 15.3, 35.4
//! expect: accept
//! issue: 8955
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   acc_prop_fn_typed_over_oc). Boundary control for the s23_5_8801 to
//!   s23_5_8803 rejects: the property's declared type mentions OC only as a
//!   function result.
module Conf;
// trace: The property's declared type is the function type () -> OC. The quoted sentence lists exactly two move-only value types, an owning inline array and an owning-classified choice (15.3); a function type is neither, so the property is not excluded. The getter returns a lambda, a fresh function value, not an OC out of storage.

public class Res
  public constructor()
  end constructor;
end Res;

public choice OC Text(owned r: Res), Empty; end OC;

public class H
  public constructor()
  end constructor;
  public property F: () -> OC => lambda() => OC.Empty;
end H;
