//! case: s23_5_8805
//! doc: spec
//! section: 23.5
//! title: a public field and an explicit method are the admitted spellings
//!   for an owning choice
//! rule: Properties and indexers whose declared type is a move-only value
//!   type (an owning inline array or an owning-classified choice,
//! cites: 23.5, 15.3, 35.4
//! expect: accept
//! issue: 8955
//! notes: Harvested from the rev-m16 review (corpus-candidates,
//!   acc_field_and_method_oc). Accepting twin of the s23_5_8801 to
//!   s23_5_8803 rejects: the same owning choice is exposed through a field
//!   and a method instead of a property.
module Conf;
// trace: OC has an owned payload, so it is an owning-classified choice (15.3). The quoted sentence excludes only properties and indexers of such a type; the same section names the admitted spellings: a regular public field, and an explicit method that returns the owned value. H.F is a field and H.Get a method, so nothing is rejected.

public class Res
  public constructor()
  end constructor;
end Res;

public choice OC Text(owned r: Res), Empty; end OC;

public class H
  public owned F: OC := OC.Empty;
  public constructor()
  end constructor;
  public method Get(): OC
    return F;
  end Get;
end H;
