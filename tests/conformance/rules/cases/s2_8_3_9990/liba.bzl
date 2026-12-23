module LibA;
import System;
public class H
  public static method Make(): Guid => Guid.Empty;
  public static method Check(g: Guid): bool => g = Guid.Empty;
end H;
