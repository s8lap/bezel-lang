//! case: l2_16_5301
//! doc: stdlib
//! section: 2.16
//! title: Shared.Clone at an owned return is a fresh owned value and is accepted
//! rule: public method Clone(): owned Shared<T>;
//! cites: 28.3.5
//! expect: accept
//! issue: 10206
//! notes: Admitting twin of the indexer-read rejection: `a[0].Clone()` is owned.
//!   Accepted on the base and tip.
module M;
import System;
public sealed class Msg
  public N: int;
  public constructor()
    N := 4;
  end constructor;
end Msg;

public class C
  public static method Ok(a: Array<Shared<Msg>>): owned Shared<Msg>
    return a[0].Clone();
  end Ok;
end C;
