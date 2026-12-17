//! case: s22_13_8502
//! doc: spec
//! section: 22.13
//! title: a raising generic static initializer runs before the static method (owned choice temporary)
//! rule: Once initialization begins for a type, all of its static fields are initialized before any of its methods can run on behalf of an outside observer
//! cites: 22.13, 22.7
//! expect: run
//! output: init
//!   caught
//! issue: 7635
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Cell
  public val: int;
  public constructor(v: int)
    val := v;
  end constructor;
end Cell;

public choice Own
  Held(owned r: Cell),
  Empty;
end Own;

public class Helper
  public static method Boom(): int
    Console.WriteLine("init");
    throw new Exception("boom");
  end Boom;
end Helper;

public class G<T>
  public static readonly X: int := Helper.Boom();

  public static method Take(owned src: Own): int
    Console.WriteLine("body");
    return X;
  end Take;
end G;

public class Program
  public static method Main()
    try
      _ := G<int>.Take(Own.Held(new Cell(1)));
    catch Exception =>
      Console.WriteLine("caught");
    end;
  end Main;
end Program;
