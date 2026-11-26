//! case: s28_3_9824
//! doc: spec
//! section: 28.3
//! title: a capture-free closure is admitted as the fill of a function-typed array
//! rule: and any collection slot. At every function-typed holder the closure bullet's sink rule holds: a store of a function value admits a capture-free value and rejects one whose source set is non-empty (a capture-bearing closure, a plain function-typed parameter, a local carrying either), judged at the site, whatever form the member is declared in.
//! cites: 28.3
//! expect: accept
//! notes: Harvested from the #9353 review (r43-rev-m152-9352-9353, ok_array_free_fill). The accepting twin of s28_3_9823: the scoped parameter is only invoked and the fill captures nothing.
module Conf;

public class Hub
  public method On(scoped handler: (double) -> ())
    handler(1.0);
    var a := new Array<(double) -> ()>(1, lambda(t: double) => Console.Write(""));
    a[0](1.0);
  end On;
end Hub;
