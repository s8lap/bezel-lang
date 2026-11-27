//! case: s28_3_5_9816
//! doc: spec
//! section: 28.3.5
//! title: interface dispatch reads the declaring signature's row: a plain-class return is a
//!   borrow
//! rule: Interface dispatch is therefore not a column: it is the declaring signature's row.
//! cites: 28.3.5, 28.8, 28.6
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3).
//!   IFactory.Peek() declares a plain `Widget` return: row 4, whichever implementation
//!   runs. Accepting twin: s28_3_5_9817.
module Conf;
import System;

public class Widget
  public N: int;

  public constructor(n: int)
    this.N := n;
  end constructor;
end Widget;


public interface IFactory
  method Make(): owned Widget;
  method Peek(): Widget;
end IFactory;

public class Fac: IFactory
  private owned w: Widget := new Widget(5);

  public method Make(): owned Widget => new Widget(this.w.N + 1);

  public method Peek(): Widget => this.w;
end Fac;

public class Eater
  public static method Take(owned x: Widget): int
    using var h := move x;
    return h.N;
  end Take;
end Eater;

public class Program
  public static method Main(): int
    using var fc := new Fac();
    var f: IFactory := fc;
    Console.WriteLine(Eater.Take(f.Peek()));
    return 0;
  end Main;
end Program;
