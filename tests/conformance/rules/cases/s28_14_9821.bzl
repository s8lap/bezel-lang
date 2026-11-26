//! case: s28_14_9821
//! doc: spec
//! section: 28.14
//! title: a call-bounded function parameter passed directly as the fill of a function-typed array is rejected
//! rule: stored into any collection, a local one included
//! cites: 28.14, 28.3
//! expect: reject
//! diagnostic: collection
//! notes: Harvested from the #9353 review (r43-rev-m152-9352-9353, c_arr_pass_direct). Stdlib 4.4 gives `Array<T>(size, fill)` as "Count = size, every slot = fill", so passing the plain function-typed parameter `handler` itself as `fill` stores it into a collection, a local one included.
module Conf;

public class Hub
  public method On(handler: (double) -> ())
    var a := new Array<(double) -> ()>(1, handler);
    a[0](1.0);
  end On;
end Hub;
