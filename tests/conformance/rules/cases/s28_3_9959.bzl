//! case: s28_3_9959
//! doc: spec
//! section: 28.3
//! title: a terminal that throws inside a callee releases the enumerator before the caller's catch runs
//! rule: Exceptions therefore do not produce leaks even under a plain `var` or an unre-bound `owned`
//!   parameter
//! cites: 28.3, 28.9
//! expect: run
//! output: 100
//!   0
//!   0
//!   0
//! notes: Harvested from the #9563 review (r43-rev-c248-9563, probe c_caller). The terminal runs in Run(),
//!   the handler is in Main; the enumerator belongs to Run's drain and is disposed on the unwind out
//!   of Run, the source by the caller's using var: caught 100, total 0, enums 0, srcs 0.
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
    if _i = 2 then throw new InvalidOperationException("boom"); end;
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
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
  public static method Run(s: IEnumerable<int>): int
    return s.Count();
  end Run;

  public static method Main()
    var caught := 0;
    var total := 0;
    for var i in 0..<100 do
      using var v: IEnumerable<int> := new TSource();
      try
        total := total + Run(v);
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
