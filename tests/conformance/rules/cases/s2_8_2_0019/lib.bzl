module LXg;

public class GCg<E>
  protected _v: E;

  public constructor(v: E)
    _v := v;
  end constructor;

  public property [i: int]: E => _v;
end GCg;
