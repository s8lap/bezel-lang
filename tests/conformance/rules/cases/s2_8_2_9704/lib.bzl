module Lib;
public record Pt(X: int, Name: string);
public class HD<T>
  public owned ds: Dictionary<string, T?>;
  public constructor(v: T)
    ds := new Dictionary<string, T?>();
    ds["k"] := v;
    ds["n"] := null;
  end constructor;
  public method Put(k: string, v: T) ds.Add(k, v); end Put;
  public method Get(): T? return ds["k"]; end Get;
  public method GetN(): T? return ds["n"]; end GetN;
end HD;
