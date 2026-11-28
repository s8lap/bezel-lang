//! case: s35_8_9695
//! doc: spec
//! section: 35.8
//! title: a generic choice implementing IComparable of itself is admitted
//! rule: providing matching public members per [§10.5](#sec-restrictions)'s enum model
//! cites: 35.8, 14.2
//! expect: accept
//! issue: 9493
//! notes: Harvested from the #9493 review (r43-rev-c229-9794, probe v22_generic_choice_icomparable, admitting
//!   control). Opt<T> lists IComparable<Opt<T>> and supplies the matching public CompareTo(other:
//!   Opt<T>): int, so the generic choice is admitted with no over-rejection of the new check.
module Conf;

public choice Opt<T>: IComparable<Opt<T>>
  None,
  Some(v: T);

  public method CompareTo(other: Opt<T>): int => 0;
end Opt;
