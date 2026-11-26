//! case: s28_3_9823
//! doc: spec
//! section: 28.3
//! title: a closure capturing a scoped function parameter is rejected as the fill of a function-typed array
//! rule: and any collection slot. At every function-typed holder the closure bullet's sink rule holds: a store of a function value admits a capture-free value and rejects one whose source set is non-empty (a capture-bearing closure, a plain function-typed parameter, a local carrying either), judged at the site, whatever form the member is declared in.
//! cites: 28.3, 28.14
//! expect: reject
//! diagnostic: collection
//! notes: Harvested from the #9353 review (r43-rev-m152-9352-9353, s_arr_direct). Stdlib 4.4 gives `Array<T>(size, fill)` as "Count = size, every slot = fill", so `fill` is stored into every collection slot. The lambda captures the scoped parameter `handler`. The accepting twin with a capture-free fill is s28_3_9824.
module Conf;

public class Hub
  public method On(scoped handler: (double) -> ())
    var a := new Array<(double) -> ()>(1, lambda(t: double) => handler(t));
    a[0](1.0);
  end On;
end Hub;
