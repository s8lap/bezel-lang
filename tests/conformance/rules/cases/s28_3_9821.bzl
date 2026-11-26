//! case: s28_3_9821
//! doc: spec
//! section: 28.3
//! title: a capture-free closure is admitted as a choice payload argument at a function-typed payload
//! rule: a store of a function value admits a capture-free value and rejects one whose source set is non-empty (a capture-bearing closure, a plain function-typed parameter, a local carrying either), judged at the site, whatever form the member is declared in.
//! cites: 28.3, 35.3
//! expect: accept
//! notes: Harvested from the #9352 review (r43-rev-m152-9352-9353, ok_free_payload). The accepting twin of s28_3_9820: the scoped parameter is only invoked, the payload lambda captures nothing, so the sink rule admits it.
module Conf;

public choice Cb
  Call(f: (double) -> ()),
  None;
end Cb;

public class Hub
  public method On(scoped handler: (double) -> ())
    handler(1.0);
    var ch := Cb.Call(lambda(t: double) => Console.Write(""));
    case ch of
      Call(g) => g(1.0),
      None => Console.Write("")
    end case;
  end On;
end Hub;
