module Lib;
public record Rec(N: int, T: string)
  public method Len(): int
    return this.T.Length;
  end Len;
end Rec;
public class Util
  public static method Take(e: Rec): int
    return e.Len();
  end Take;
end Util;
