//! case: s28_8_1_9817
//! doc: spec
//! section: 28.8.1
//! title: the replacing move's with clause is admitted at an owned argument position
//! rule: The result is owned and is discharged under
//!   [§28.3](#sec-local-variables-ownership-and-borrows) like any other owned
//!   value: bound (`var old := move _r with fresh;`, `using var old := move
//!   _r;`), passed to an `owned` parameter (`Take(move _r with fresh)`),
//!   returned under an `owned` return (`return move _r with fresh;`), or left
//!   as an unbound temporary disposed at its full expression's end.
//! cites: 28.8.1, 9.5, 22.3, 28.3
//! expect: accept
//! issue: 5923
//! notes: Harvested from the #7724 review (rev-n09's s28_8_1_0034), rewritten
//!   The RED row's tracker is #5923 — the replacing `move` is not
//!   lowered at all — and #7724 is the review's own issue for this
//!   position.
//!   from the spec's own example. The existing corpus carries the replacing
//!   move at a LOCAL DECLARATION (s28_8_1_0017) and at an owned RETURN
//!   (s28_8_1_0025); the owned-ARGUMENT position is the third, and the one
//!   #7724 is about. The reviewer's program moved an owned field out of a
//!   BORROW (`h: Holder`), which §28.8 rejects for a reason of its own, so
//!   this one moves the enclosing instance's own field instead — the only
//!   spec-legal way to write it. RED on the base: the replacing move is not
//!   lowered at all yet (#5923), and the base's second diagnostic — the
//!   field-restoration rule — is a consequence of that same missing lowering,
//!   since §28.8.1's exchange stores the replacement "in one step with no
//!   intermediate state" and never leaves the field moved-from.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `Sink.Take(move F with new Res());` is the replacing move on the
// enclosing instance's own owned field, and the `with` clause is not followed
// by `(` and `Identifier :=`, so §9.5's tie-break reads it as the
// replacement clause. §28.8.1 says the result is owned and may be "passed to
// an `owned` parameter (`Take(move _r with fresh)`)", so the call is
// admitted. The exchange stores the replacement in the field and yields the
// field's previous value, owned, so the field is never left moved-from and
// the disposal of the instance is sound.

public class Res
  public constructor()
  end constructor;
end Res;

public class Holder
  public owned F: Res := new Res();
  public constructor()
  end constructor;
  public method Swap()
    Sink.Take(move F with new Res());
  end Swap;
end Holder;

public class Sink
  public static method Take(owned r: Res)
    _ := r;
  end Take;
end Sink;
