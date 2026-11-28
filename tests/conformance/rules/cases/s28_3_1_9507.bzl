//! case: s28_3_1_9507
//! doc: spec
//! section: 28.3.1
//! title: an earlier argument that throws leaves no source behind and the exception is caught
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 0
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r03_earlier_arg_throws). Boom(i) throws
//!   for every i >= 0, so Run never completes and r stays 0: the total is 0 whichever order the two
//!   arguments are produced in. Run rows cannot see the leak or the double free; the base failure is a
//!   heap-use-after-free. Base-green control.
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

public class TSource: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;

public class Program
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end;
    return i;
  end Boom;

  public static method Run(k: int, v: IEnumerable<int>): int
    return k + v.Count();
  end Run;

  public static method Note()
  end Note;

  public static method Try1(i: int): int
    var r := 0;
    try
      r := Run(Boom(i), new TSource());
    catch
      InvalidOperationException => Note()
    end try;
    return r;
  end Try1;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + Try1(i);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
