//! case: s28_3_9987
//! doc: spec
//! section: 28.3
//! title: terminal over a new temporary disposes the temporary once at the end of the full expression
//! rule: Such a temporary is disposed at the **end of the full expression** in which it is produced
//! cites: 28.3.11, 28.9
//! expect: run
//! output: 0
//!   800
//!   0
//!   200
//! notes: Harvested from the #9840 review (r43-rev-c256-9840, probe c3_new_temp__nothrow). Twin of the field
//!   cases: here the source IS a fresh unbound owned temporary, disposed once per Run (200 destructions,
//!   no field). No throw: caught 0, total 800. Counters, not destructor prints: live is constructions
//!   minus destructions and dtors the number of destructions, both read after Drive returns (the holder
//!   is disposed at Drive's scope end).
module Conf;

public class Tally
  public static live: int := 0;
  public static dtors: int := 0;
end Tally;

public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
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
