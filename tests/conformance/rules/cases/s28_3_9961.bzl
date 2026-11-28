//! case: s28_3_9961
//! doc: spec
//! section: 28.3
//! title: a terminal that throws inside an iterator body releases its enumerator and using var source
//! rule: Exceptions therefore do not produce leaks even under a plain `var` or an unre-bound `owned`
//!   parameter
//! cites: 28.3, 28.9, 29.2
//! expect: run
//! output: 100
//!   0
//!   0
//!   0
//! notes: Harvested from the #9563 review (r43-rev-c248-9563, probe z/nest_yield). The outer Sum() resumes
//!   Gen, whose body drains a throwing source with Count(); the exception unwinds the inner drain
//!   (enumerator disposed) and the iterator's using var s: caught 100, total 0 (Sum never completes),
//!   enums 0, srcs 0.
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
  public static method Gen(): IEnumerable<int>
    yield return 1;
    using var s: IEnumerable<int> := new TSource();
    yield return s.Count();
    yield return 3;
  end Gen;

  public static method Main()
    var caught := 0;
    var total := 0;
    for var i in 0..<100 do
      try
        var g := Gen();
        total := total + g.Sum();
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
