//! case: s28_14_9820
//! doc: spec
//! section: 28.14
//! title: a closure capturing a call-bounded function parameter is rejected as a choice payload argument
//! rule: It may not be stored in a field of any object (a property or indexer assignment is such a store, and so is a store into a function-typed record component, choice payload or inline-array slot, a local array's included,
//! cites: 28.14, 28.3, 35.3
//! expect: reject
//! diagnostic: call-bounded
//! notes: Harvested from the #9352 review (r43-rev-m152-9352-9353, c_direct). The call-bounded twin of s28_3_9820: `handler` is a plain function-typed parameter (no `scoped`), so the callee receives it for the call only; a closure capturing it and stored in a choice payload is a store into a function-typed choice payload.
module Conf;

public choice Cb
  Call(f: (double) -> ()),
  None;
end Cb;

public class Hub
  public method On(handler: (double) -> ())
    var ch := Cb.Call(lambda(t: double) => handler(t));
    case ch of
      Call(g) => g(1.0),
      None => Console.Write("")
    end case;
  end On;
end Hub;
