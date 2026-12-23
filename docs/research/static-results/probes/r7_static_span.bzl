module M;
import System;
static class P
  public static method Tail(s: ReadOnlyArraySpan<int>): ReadOnlyArraySpan<int> => s;
end P;
class Program
  public static method Main(): int
    var a: Array<int> := [1, 2, 3];
    var r := P.Tail(a.AsSpan());
    Console.WriteLine(r[0]);
    return 0;
  end Main;
end Program;
