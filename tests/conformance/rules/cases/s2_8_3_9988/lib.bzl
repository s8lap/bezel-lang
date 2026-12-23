module Lib;
import System;
public class H
  public static method Is(o: Object): bool => o is Guid;
  public static method IsD(o: Object): bool => o is TimeSpan;
  public static method IsI(o: Object): bool => o is int;
end H;
