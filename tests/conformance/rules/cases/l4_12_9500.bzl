//! case: l4_12_9500
//! doc: stdlib
//! section: 4.12
//! title: a source is drained through its own enumerator class beside an unrelated generic enumerator
//! rule: method GetEnumerator(): owned IEnumerator<T>;
//! cites: 4.12, 5, 14.2, 29.11
//! expect: run
//! output: 800
//! notes: Harvested from the #9841 review (r43-rev-c270-9841, probe mixed_named_t99, with the call counter
//!   dropped because the number of GetEnumerator calls per terminal is not specified).
//!   TSource.GetEnumerator returns a TEnum, which yields 1..4, so Count() is 4 and 200 iterations give
//!   800. The unrelated generic GEn<T> in the module must not be driven in its place (base: heap-buffer-
//!   overflow in GEn's Current getter).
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

public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: T => _v;
end GEn;

public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var s := new TSource();
      var v: IEnumerable<int> := s;
      total := total + v.Count();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
