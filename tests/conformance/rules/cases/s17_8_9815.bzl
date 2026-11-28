//! case: s17_8_9815
//! doc: spec
//! section: 17.8
//! title: terminal over a nullable parameter read with ! leaves the caller's field to its holder
//! rule: The operator is purely a type-system assertion (with a runtime null check); it does not move, copy, or borrow beyond what reading `x` already does.
//! cites: 17.8, 28.3, 28.9
//! expect: run
//! output: 0
//!   800
//!   0
//!   1
//! notes: Harvested from the #9845 review (r43-rev-c262-9845, probe param_bang__nothrow). The parameter p is a
//!   borrow of the caller's field; p! keeps p's source and does not dispose it. Trace: the source yields
//!   1..4 per enumeration.  No throw: caught 0, total 800. Counters, not destructor prints: live is
//!   constructions minus destructions and dtors the number of destructions, both read after Drive returns
//!   (the holder is disposed at Drive's scope end).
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
  private owned _s: IEnumerable<int>? := new TSource();
  public method Go(p: IEnumerable<int>?): int
    return p!.Count();
  end Go;
  public constructor() end constructor;
  public method Run(): int
    return Go(_s);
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
