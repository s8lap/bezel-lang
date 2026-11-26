//! case: s28_3_9822
//! doc: spec
//! section: 28.3
//! title: the declared-result form of a choice construction rejects a scoped capture in the payload too
//! rule: a record component, a choice case's payload field, an inline-array slot, … At every function-typed holder the closure bullet's sink rule holds: a store of a function value admits a capture-free value and rejects one whose source set is non-empty (a capture-bearing closure, a plain function-typed parameter, a local carrying either), judged at the site, whatever form the member is declared in.
//! cites: 28.3, 35.3
//! expect: reject
//! diagnostic: payload
//! notes: Harvested from the #9352 review (r43-rev-m152-9352-9353, s_declres_expr). The construction is the bare `Call(...)` form whose choice type comes from the method's declared result (35.3, the declared-result form is named in the stores list). The lambda captures the scoped parameter `handler`.
module Conf;

public choice Cb
  Call(f: (double) -> ()),
  None;
end Cb;

public class Hub
  private method Mk(scoped handler: (double) -> ()): Cb => Call(lambda(t: double) => handler(t));

  public method On(scoped handler: (double) -> ())
    var ch := Mk(handler);
    case ch of
      Call(g) => g(1.0),
      None => Console.Write("")
    end case;
  end On;
end Hub;
