module Lib;
public class Box<T>
  protected _v: T;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method Get(): T
    return _v;
  end Get;
  public property PF: T => this.Get();
end Box;
