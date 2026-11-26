//! case: s28_3_9825
//! doc: spec
//! section: 28.3
//! title: a function value read back from a field is admitted as a choice payload argument
//! rule: A function value **read** from any holder — a field, a property or indexer (any getter's result leaves through its return slot, a holder), a component, a payload bound out by a pattern ([§35.5](#sec-choice-matching)), a slot — carries the empty set, as provenance clause 5 reads one from a field;
//! cites: 28.3, 35.3
//! expect: accept
//! notes: Harvested from the #9352 review (r43-rev-m152-9352-9353, ok_readback_payload). The boundary of the payload check: the field `_f` is a holder (capture-free store), and what is read back out of it carries the empty set, so it is admitted at the payload. The scoped parameter is only invoked.
module Conf;

public choice Cb
  Call(f: (double) -> ()),
  None;
end Cb;

public class Hub
  private _f: ((double) -> ())? := null;

  public method On(scoped handler: (double) -> ())
    handler(1.0);
    _f := lambda(t: double) => Console.Write("");
    var ch := Cb.Call(_f!);
    case ch of
      Call(g) => g(1.0),
      None => Console.Write("")
    end case;
  end On;
end Hub;
