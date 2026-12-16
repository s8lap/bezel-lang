module Lib;
public interface IA
  method Get(s: string): string;
end IA;
public record Rec(N: int, T: string): IA
  public method Get(s: string): string
    return s + this.T;
  end Get;
end Rec;
