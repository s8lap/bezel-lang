module Lib;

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
  public static live: int := 0;
  public static made: int := 0;

  public constructor()
    TSource.live := TSource.live + 1;
    TSource.made := TSource.made + 1;
  end constructor;

  destructor
    TSource.live := TSource.live - 1;
  end destructor;

  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;

public class Box
  public constructor() end constructor;

  public method Take(v: IEnumerable<int>): int
    return v.Count();
  end Take;

  public method Mix(n: int, v: IEnumerable<int>): int
    return n + v.Count();
  end Mix;

  public method Two(a: IEnumerable<int>, b: IEnumerable<int>): int
    return a.Count() + b.Count();
  end Two;
end Box;

public class Runner
  public static method Make(): owned TSource
    return new TSource();
  end Make;
end Runner;
