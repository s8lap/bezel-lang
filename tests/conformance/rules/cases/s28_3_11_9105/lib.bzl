module Lib;

public class Stats
  public static made: int := 0;
  public static freed: int := 0;
  public static caught: int := 0;
end Stats;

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
  public constructor() Stats.made := Stats.made + 1; end constructor;
  destructor
    Stats.freed := Stats.freed + 1;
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
end Box;
