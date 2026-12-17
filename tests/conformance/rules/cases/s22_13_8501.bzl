//! case: s22_13_8501
//! doc: spec
//! section: 22.13
//! title: a raising generic static initializer runs before the static method (owned class argument moved)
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

public class Helper
  public static method Boom(): int
    Console.WriteLine("init");
    throw new Exception("boom");
  end Boom;
end Helper;

public class G<T>
  public static readonly X: int := Helper.Boom();

  public static method Take(owned src: Cell): int
    Console.WriteLine("body");
    return X + src.val;
  end Take;
end G;

public class Program
  public static method Main()
    var a := new Cell(1);
    try
      _ := G<int>.Take(move a);
    catch Exception =>
      Console.WriteLine("caught");
    end;
  end Main;
end Program;
