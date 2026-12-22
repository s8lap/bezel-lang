//! case: s28_14_2714
//! doc: spec
//! section: 28.14
//! title: an owned-return instance method may not forward with Add and return something else
//! rule: an instance or extension method whose return is `owned`: both the receiver and the returned object
//! cites: 28.14
//! expect: reject
//! diagnostic: callee's bound
//! issue: 9275
module Conf;

import System.Threading;

public class Token
  public constructor()
  end constructor;
end Token;
public class Keeper
  private owned readonly _changed: EventSource<double> := new();
  private scoped _h: ((double) -> ())?;
  public method Keep(scoped h: (double) -> ()): owned Token
    _changed.Add(h);
    return new Token();
  end Keep;
  public method Fire()
    _h?(1.0);
    _changed.Raise(1.0);
  end Fire;
end Keeper;
