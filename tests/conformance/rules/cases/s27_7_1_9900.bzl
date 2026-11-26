//! case: s27_7_1_9900
//! doc: spec
//! section: 27.7.1
//! title: method references over one class-typed receiver compare equal, over
//!   another unequal, 200 times
//! rule: A **method reference** equals another method reference iff both denote
//!   the **same method** and, for instance references, are bound to the **same
//!   receiver**
//! cites: 27.7.1, 27.6
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9386 review (r43-rev-m206-9386, probe
//!   p02_bound_value_receivers). Per iteration: `a.Get = a.Get` true (+1), `a.Get
//!   = b.Get` false (different receiver), `s = a.Get` true (+1, s was formed over
//!   a), `b.Get <> s` true (+1); 3 * 200 = 600. The leak side of the review is
//!   not observable here.
module Conf;

import System;

public class Box
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Get(i: int): int => v + i;
end Box;

public class Program
  public static method Main(): int
    var t := 0;
    var a := new Box(1);
    var b := new Box(2);
    var s := a.Get;
    for var i in 0 ..< 200 do
      if a.Get = a.Get then t := t + 1; end if;
      if a.Get = b.Get then t := t + 100; end if;
      if s = a.Get then t := t + 1; end if;
      if b.Get <> s then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
