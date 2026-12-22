//! case: s28_14_2707
//! doc: spec
//! section: 28.14
//! title: an owned-return instance method may not return a registration on a token it does not own
//! rule: severed by the returned `Subscription` alone, but `x := k.Watch(…)` bounds the captures by `k`
//! cites: 28.14, 6.1
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

import System.Threading;

public class Keeper
  public method OnCancel(tok: CancellationToken, scoped cb: () -> ()): owned Subscription => tok.Register(cb);
end Keeper;
