//! case: s28_3_9958
//! doc: spec
//! section: 28.3
//! title: a factory-produced source drained by a terminal that throws is released during the unwind
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding by
//!   the same implicit `try`/`finally` mechanism as named locals
//! cites: 28.3, 28.9
//! expect: run
//! output: 100
//!   0
//!   0
//!   0
//! notes: Harvested from the #9563 review (r43-rev-c248-9563, probe b_temp_factory). `Make()` returns an
//!   owned IEnumerable<int>, so the call result is an unbound owned temporary; the terminal throws,
//!   the unwind disposes the temporary and the enumerator: caught 100, total 0, enums 0, srcs 0.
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
  public static method Make(): owned IEnumerable<int>
    return new TSource();
  end Make;

  public static method Main()
    var caught := 0;
    var total := 0;
    for var i in 0..<100 do
      try
        total := total + Make().Count();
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
