//! case: s28_14_2706
//! doc: spec
//! section: 28.14
//! title: a user IEvent<T> may not keep its handler in a field of its own
//! rule: every user-authored body of such a method — an `override`, and an implementation of an interface method whose return is `owned` … included — meets both
//! cites: 28.14, 6.5
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

import System.Threading;

public class Ticks: IEvent<double>
  private owned readonly _source: EventSource<double> := new();
  private scoped _h: ((double) -> ())?;
  public method Subscribe(scoped handler: (double) -> ()): owned Subscription
    _h := handler;
    return _source.Subscribe(lambda(x) => ());
  end Subscribe;
end Ticks;
