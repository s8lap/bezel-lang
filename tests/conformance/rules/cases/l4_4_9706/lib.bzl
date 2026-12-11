module Lib;
public record Pt(X: int, Y: long);
public enum Col: byte
  Red, Blue;
end Col;
public class Util
  public static method MkNull(): owned Array<Pt?>
    return new Array<Pt?>(3, null);
  end MkNull;
  public static method MkVal(): owned Array<Pt?>
    return new Array<Pt?>(3, new Pt(1, 2L));
  end MkVal;
end Util;
