module Lib;
public class B<T>
  protected _v: T;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method Get(): T
    return _v;
  end Get;
  public method Id(x: T): T
    return x;
  end Id;
  public property PA: T => this.Get();
  public property PN: T => this.Id(this.PA);
end B;
