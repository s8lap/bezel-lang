//! case: s28_3_9960
//! doc: spec
//! section: 28.3
//! title: a named source is borrowed by a throwing terminal and stays alive and reusable afterwards
//! rule: Exceptions therefore do not produce leaks even under a plain `var` or an unre-bound `owned`
//!   parameter
//! cites: 28.3, 28.9
//! expect: run
//! output: 100
//!   0
//!   1
//!   0
//! notes: Harvested from the #9563 review (r43-rev-c248-9563, probe c_reuse_after). v is a named local;
//!   calling a terminal on it borrows the receiver, so the throwing drain disposes only its own
//!   enumerator: after 100 throwing drains caught 100, enums 0, srcs 1 (v still alive and drained
//!   again each iteration); the explicit Dispose then brings srcs to 0.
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
  public static method Main()
    var v: TSource := new TSource();
    var caught := 0;
    for var i in 0..<100 do
      try
        Console.WriteLine(v.Count());
      catch
        var e: InvalidOperationException => caught := caught + 1;
      end;
    end for;
    Console.WriteLine(caught);
    Console.WriteLine(Tally.enums);
    Console.WriteLine(Tally.srcs);
    v.Dispose();
    Console.WriteLine(Tally.srcs);
  end Main;
end Program;
