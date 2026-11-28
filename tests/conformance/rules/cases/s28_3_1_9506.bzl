//! case: s28_3_1_9506
//! doc: spec
//! section: 28.3.1
//! title: a fresh source whose callee throws is disposed on the exception edge and the exception is caught
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 0
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r02_try_finally_callee_throws). Run counts
//!   4 and throws, the catch arm absorbs it, so r stays 0 in every call and the total is 0 (a non-
//!   throwing run would print 800). Run rows cannot see the leak or the double free; the base failure is
//!   a heap-use-after-free.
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
  public static method Run(v: IEnumerable<int>): int
    var n := v.Count();
    if n = 4 then throw new InvalidOperationException("x"); end;
    return n;
  end Run;

  public static method Note()
  end Note;

  public static method Try1(): int
    var r := 0;
    try
      r := Run(new TSource());
    catch
      InvalidOperationException => Note()
    end try;
    return r;
  end Try1;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + Try1();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
