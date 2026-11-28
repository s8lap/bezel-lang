//! case: s28_3_9953
//! doc: spec
//! section: 28.3
//! title: a terminal whose Current getter throws releases the enumerator (interface receiver)
//! rule: Exceptions therefore do not produce leaks even under a plain `var` or an unre-bound `owned`
//!   parameter
//! cites: 28.3, 28.9, 29.2
//! expect: run
//! output: 100
//!   0
//!   0
//!   0
//! notes: Harvested from the #9563 review (r43-rev-c248-9563, probe a_i_if_n-1_c2_count). The drain's
//!   enumerator is an owned value held by the stdlib §5 terminal; an exception that escapes the
//!   terminal must not leave it undisposed, so the live-enumerator and live-source counters are both
//!   0 after 100 iterations; every iteration throws, so caught is 100 and total is 0. Counters (not
//!   destructor prints) so the number of enumerators a drain creates is not asserted.
module Conf;

public class Tally
  public static enums: int := 0;
  public static srcs: int := 0;
end Tally;

public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor()
    Tally.enums := Tally.enums + 1;
  end constructor;
  destructor
    Tally.enums := Tally.enums - 1;
  end destructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int
    get => do
      if _i = 2 then throw new InvalidOperationException("boom"); end;
      return _i;
    end;
  end Current;
end TEnum;

public class TSource: IEnumerable<int>
  public constructor()
    Tally.srcs := Tally.srcs + 1;
  end constructor;
  destructor
    Tally.srcs := Tally.srcs - 1;
  end destructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;

public class Program
  public static method Main()
    var caught := 0;
    var total := 0;
    for var i in 0..<100 do
      using var v: IEnumerable<int> := new TSource();
      try
        total := total + v.Count();
      catch
        var e: InvalidOperationException => caught := caught + 1;
      end;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine(total);
    Console.WriteLine(Tally.enums);
    Console.WriteLine(Tally.srcs);
  end Main;
end Program;
