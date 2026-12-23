module Lib;

public class Src
  public static method Make(a: Array<int>): ICollection<int>?
    return a;
  end Make;

  public static method MakeL(a: Array<int>): IList<int>?
    return a;
  end MakeL;

  public static method None(a: Array<int>): ICollection<int>?
    return null;
  end None;
end Src;
