module Lib;
public record Rec(N: int, T: string)
  public method Len(): int
    return this.T.Length;
  end Len;
end Rec;
