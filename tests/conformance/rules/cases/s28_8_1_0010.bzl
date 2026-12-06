//! case: s28_8_1_0010
//! doc: spec
//! section: 28.8.1
//! title: a bare take of a non-nullable owned field in a constructor body requires the `with` clause
//! rule: Where the location's declared type is nullable ... the `with`
//!   clause may be omitted: `move x.f` stores `null`. Where it is not, the
//!   clause is required; its absence is a compile error naming the two
//!   remedies — `move x.f with fresh`, or a nullable declaration
//! cites: 28.8.1
//! expect: reject
//! diagnostic: the `with` clause is required
module Conf;

// The verdict was CORRECTED here, not matched to a compiler. This case
// stated the pre-v0.336 text ("After the first assignment, `move` is
// permitted, with the same field-restoration rule applying to constructor
// exit paths"), and the field-restoration rule was DELETED by §28.8.1's
// v0.336 replacing `move`. The current text (v0.336, v0.337) is §28.8.1
// *Constructors and destructors*: "Inside a constructor body, the field has
// no value to move until it has been assigned. After the first assignment,
// the replacing `move` is admitted as in any other body" — and
// the replacing `move` is `move x.f with e`; the bare take of a
// non-nullable owned field is a compile error (K9.3: "no body takes a
// non-nullable owned location bare").
//
// The program is unchanged: the field is assigned, then taken bare, then
// reassigned — the shape the retired restoration window admitted, because
// the window was closed by the restoring store. The spec's own remedy,
// `move _resource with new Widget();`, is not lowered yet (tracker #5923),
// so the case states the verdict the spec requires and the program stays.

public class Widget
  public constructor()
  end constructor;
end Widget;

public class Holder
  private owned _resource: Widget;

  public constructor()
    _resource := new Widget();
    var old := move _resource;
    _resource := new Widget();
    old.Dispose();
  end constructor;
end Holder;
