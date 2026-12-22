module Lib;
public class EnA: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnA;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class EnT<T>: IEnumerator<int>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnT;
public class GSrc<T>: IEnumerable<int>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end GSrc;
