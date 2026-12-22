//! case: s28_14_2712
//! doc: spec
//! section: 28.14
//! title: a forward bound to a local and returned later is not read through
//! rule: The returned forward is read only as the returned call itself: a binding of it returned later … [is] not read through (liftable)
//! cites: 28.14
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

import System.Threading;

public class Hub
  private owned readonly _changed: EventSource<double> := new();
  public method OnChanged(scoped h: (double) -> ()): owned Subscription
    var s := _changed.Subscribe(h);
    return s;
  end OnChanged;
end Hub;
