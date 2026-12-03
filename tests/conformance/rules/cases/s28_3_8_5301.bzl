//! case: s28_3_8_5301
//! doc: spec
//! section: 28.3.8
//! title: an indexer read of a Shared element returned at an owned return is a borrow and is rejected
//! rule: A borrowed local may not be returned from a method whose return type is
//!   `owned`.
//! cites: 28.3.4
//! expect: reject
//! diagnostic: borrow cannot be returned
//! issue: 10206
//! notes: 28.3.4 producers: `Indexer access coll[i]` is Borrowed. Accepted on the
//!   base, rejected on the tip.
module M;
import System;
public sealed class Msg
  public N: int;
  public constructor()
    N := 4;
  end constructor;
end Msg;

public class C
  public static method Bad(a: Array<Shared<Msg>>): owned Shared<Msg>
    return a[0];
  end Bad;
  public static method Main(): int
    return 0;
  end Main;
end C;
