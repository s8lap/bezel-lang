module Lib;
public class B<T>
  protected _s: string;
  public constructor()
    _s := "abc";
  end constructor;
  public property PS: string => this._s;
  public property PC: string => this.PS + "!";
  public property PD: string => this.PS + this.PS;
end B;
