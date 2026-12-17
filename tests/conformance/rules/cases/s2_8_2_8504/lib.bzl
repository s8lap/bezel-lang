module Lib;
public class B<T>
  protected _v: T;
  protected _s: string;
  public constructor(v: T)
    _v := v;
    _s := "abc";
  end constructor;
  public property PS: string
    get => this._s;
    set => this._s := value + "!";
  end PS;
  public property PN: string
    get => do
      this.PS := this._s;
      return this.PS;
    end;
  end PN;
end B;
