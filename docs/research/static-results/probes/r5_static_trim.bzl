module M;
import System;
static class P
  public static method Tail(s: ReadOnlyStringSpan): ReadOnlyStringSpan => s.Slice(1, s.Length - 1);
end P;
class Program
  public static method Main(): int
    Console.WriteLine(P.Tail("hello".AsSpan()).ToString());
    return 0;
  end Main;
end Program;
