module LXf;

public class GCf<E>
  protected _v: E;

  public constructor(v: E)
    _v := v;
  end constructor;

  public property [i: int]: E => _v;
end GCf;
