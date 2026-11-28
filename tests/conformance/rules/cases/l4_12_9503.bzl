//! case: l4_12_9503
//! doc: stdlib
//! section: 4.12
//! title: an exception from a nested enumerator's MoveNext reaches the terminal's caller
//! rule: method GetEnumerator(): owned IEnumerator<T>;
//! cites: 4.12, 5, 14.2, 31
//! expect: run
//! output: 300000
//! notes: Harvested from the #9841 review (r43-rev-c270-9841, probe p4_throw). Inner.MoveNext raises
//!   InvalidOperationException on its third call, so the Count() terminal never completes and the catch
//!   arm runs once per iteration: 300 hits of 1000 give 300000. A completing Count() would add nothing to
//!   the tally and print 0. The unrelated IEnumerator<int> decoy Dec must not be driven instead.
module Conf;

public class Dec: IEnumerator<int>
  public constructor() end constructor;
  public method MoveNext(): bool return false; end MoveNext;
  public property Current: int => 0;
end Dec;

public class Inner: IEnumerator<string>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    if _i = 3 then throw new InvalidOperationException("boom"); end;
    return true;
  end MoveNext;
  public property Current: string => "s";
end Inner;

public class InnerSrc: IEnumerable<string>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new Inner();
  end GetEnumerator;
end InnerSrc;

public class Tally
  private _n: int := 0;
  public constructor() end constructor;
  public method Hit() _n := _n + 1000; end Hit;
  public property N: int => _n;
end Tally;

public class Program
  public static method Main(): int
    using var t := new Tally();
    for var i in 0 ..< 300 do
      var s: IEnumerable<string> := new InnerSrc();
      try
        var c := s.Count();
      catch
        InvalidOperationException => t.Hit()
      end try;
    end for;
    Console.WriteLine(t.N.ToString());
    return 0;
  end Main;
end Program;
