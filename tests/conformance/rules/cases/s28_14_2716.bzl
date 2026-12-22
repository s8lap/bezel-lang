//! case: s28_14_2716
//! doc: spec
//! section: 28.14
//! title: an owned-return async method keeps no scoped callback
//! rule: such a callee whose return is `owned` keeps no callback
//! cites: 28.14, 28.3.5
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

import System.Threading;

public class Hub
  private owned readonly _changed: EventSource<double> := new();
  public async method SubAsync(scoped h: (double) -> ()): owned OwningTask<Subscription>
    return _changed.Subscribe(h);
  end SubAsync;
end Hub;
