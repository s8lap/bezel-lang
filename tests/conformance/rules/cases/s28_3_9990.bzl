//! case: s28_3_9990
//! doc: spec
//! section: 28.3
//! title: terminal over a plain parameter borrow leaves the source to the caller local
//! rule: Every class instance is reclaimed by compiler-inserted code at its **holder's release point** — scope end for a local
//! cites: 28.3, 28.9
//! expect: run
//! output: 0
//!   800
//!   0
//!   201
//! notes: Harvested from the #9840 review (r43-rev-c256-9840, probe c2_param_twin__nothrow). Twin: the callee
//!   borrows its parameter, the caller local t is disposed at Run scope end: 200 locals + the holder
//!   field = 201 destructions. No throw: caught 0, total 800. Counters, not destructor prints: live is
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
  private owned _s: IEnumerable<int> := new TSource();
  public method RunP(p: IEnumerable<int>): int
    return p.Count();
  end RunP;
  public constructor() end constructor;
  public method Run(): int
    var t := new TSource();
    return RunP(t);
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
