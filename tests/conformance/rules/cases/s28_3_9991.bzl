//! case: s28_3_9991
//! doc: spec
//! section: 28.3
//! title: terminal over a new temporary is disposed once even when MoveNext throws
//! rule: Such a temporary is disposed at the **end of the full expression** in which it is produced
//! cites: 28.3.11, 29.2
//! expect: run
//! output: 200
//!   0
//!   0
//!   200
//! notes: Harvested from the #9840 review (r43-rev-c256-9840, probe c3_new_temp__throw). Twin: an exception
//!   out of the terminal still reaches the temporary's full-expression boundary exactly once. MoveNext
//!   throws on its third call, so every Run raises: caught 200, total 0. Counters, not destructor prints:
//!   live is constructions minus destructions and dtors the number of destructions, both read after Drive
//!   returns (the holder is disposed at Drive's scope end).
module Conf;

public class Tally
  public static live: int := 0;
  public static dtors: int := 0;
end Tally;

public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _i = 2 then throw new InvalidOperationException("boom"); end;
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;

public class TSource: IEnumerable<int>
  public constructor()
    Tally.live := Tally.live + 1;
  end constructor;
  destructor
    Tally.live := Tally.live - 1;
    Tally.dtors := Tally.dtors + 1;
  end destructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;

public class Holder
  public constructor() end constructor;
  public method Run(): int
    return (new TSource()).Count();
  end Run;
end Holder;

public class Program
  public static method Drive()
    using var h := new Holder();
    var caught := 0;
    var total := 0;
    for var i in 0 ..< 200 do
      try
        total := total + h.Run();
      catch
        var e: InvalidOperationException => caught := caught + 1;
      end;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine(total);
  end Drive;

  public static method Main()
    Drive();
    Console.WriteLine(Tally.live);
    Console.WriteLine(Tally.dtors);
  end Main;
end Program;
