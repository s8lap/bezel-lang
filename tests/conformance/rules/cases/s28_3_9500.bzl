//! case: s28_3_9500
//! doc: spec
//! section: 28.3
//! title: a fresh source with a destructor is disposed exactly once per call
//! rule: the holder is responsible for disposing the referenced object exactly once
//! cites: 28.3.1, 28.3.11, 28.2
//! expect: run
//! output: disposed
//!   disposed
//!   disposed
//!   12
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r18_disposable_source). Each Run(new
//!   DSrc()) is an unbound owned temporary at a borrowing formal, disposed once at the end of its full
//!   expression, so the destructor prints once per call (three lines) and the sum of three counts of 4 is
//!   12. The destructor line is written after Count() has returned and before the next iteration starts,
//!   so the interleaving with the final line is fixed by statement order.
module Conf;

public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;

public class DSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
  destructor
    Console.WriteLine("disposed");
  end destructor;
end DSrc;

public class Program
  public static method Run(v: IEnumerable<int>): int
    return v.Count();
  end Run;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 3 do
      total := total + Run(new DSrc());
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
