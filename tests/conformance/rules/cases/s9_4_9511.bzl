//! case: s9_4_9511
//! doc: spec
//! section: 9.4
//! title: an extension over a record receiver storing into the receiver's own
//!   inline-array field is rejected
//! rule: extension members over a value-kind receiver
//!   ([§26.7](#sec-ownership-in-extensions)) read identically
//! cites: 9.4, 26.7
//! expect: reject
//! diagnostic: receiver
//! issue: 8088
//! notes: Harvested from the r45-m68-record-inline-elem-store (s9_4_0048)
//!   review (corpus-candidates).
module Conf;
// trace: Grid is a record (value kind), so an extension member over it reads as a record method body (9.4):
//   `this._cells[i] := 1` is an inline-array-field chain rooted at this, a store into the receiver's own
//   storage: rejected.

public record Grid
  private _cells: [3]int;

  public constructor()
    _cells := [0, 0, 0];
  end constructor;
end Grid;

extension Grid
  public method Mark(i: int)
    this._cells[i] := 1;
  end Mark;
end;
