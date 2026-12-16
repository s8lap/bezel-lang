module Lib;

public interface IHas<T>
  readonly property P: T;
end IHas;
public class CS: IHas<string>
  protected _v: string;
  public constructor(v: string) _v := v; end constructor;
  public property P: string
    get => do
      return _v;
    end;
  end P;
end CS;
