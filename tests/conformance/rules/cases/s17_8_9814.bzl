//! case: s17_8_9814
//! doc: spec
//! section: 17.8
//! title: terminal over Make()! disposes the fresh temporary once when MoveNext throws
//! rule: a fresh producer's `!` is owned
//! cites: 17.8, 28.3, 28.3.11
//! expect: run
//! output: 200
//!   0
//!   0
//!   200
//! notes: Harvested from the #9845 review (r43-rev-c262-9845, probe call_bang__throw). Control with an
//!   exception escaping the terminal.  MoveNext throws on its third call, so every Run raises: caught
//!   200, total 0. Counters, not destructor prints: live is constructions minus destructions and dtors
//!   the number of destructions, both read after Drive returns (the holder is disposed at Drive's scope
//!   end).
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
  public method Make(): owned IEnumerable<int>?
    return new TSource();
  end Make;
  public constructor() end constructor;
  public method Run(): int
    return Make()!.Count();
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
