//! case: s28_3_9820
//! doc: spec
//! section: 28.3
//! title: a closure capturing a scoped function parameter is rejected as a choice payload argument
//! rule: a record component, a choice case's payload field, an inline-array slot, … At every function-typed holder the closure bullet's sink rule holds: a store of a function value admits a capture-free value and rejects one whose source set is non-empty (a capture-bearing closure, a plain function-typed parameter, a local carrying either), judged at the site, whatever form the member is declared in.
//! cites: 28.3, 28.14, 35.3
//! expect: reject
//! diagnostic: payload
//! notes: Harvested from the #9352 review (r43-rev-m152-9352-9353, s_direct). The payload `f` is declared at a function type, so it is a function-typed holder; the lambda captures the `scoped` parameter `handler`, so its source set is non-empty. Deletion test: replacing the lambda body with a capture-free one is the accepting twin s28_3_9821.
module Conf;

public choice Cb
  Call(f: (double) -> ()),
  None;
end Cb;

public class Hub
  public method On(scoped handler: (double) -> ())
    var ch := Cb.Call(lambda(t: double) => handler(t));
    case ch of
      Call(g) => g(1.0),
      None => Console.Write("")
    end case;
  end On;
end Hub;
