//! case: s28_14_2713
//! doc: spec
//! section: 28.14
//! title: an owned-return instance method may not forward with += and return something else
//! rule: a `+=` statement is never the returned value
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
    _changed += h;
    return new Token();
  end Keep;
  public method Fire()
    _h?(1.0);
    _changed.Raise(1.0);
  end Fire;
end Keeper;
