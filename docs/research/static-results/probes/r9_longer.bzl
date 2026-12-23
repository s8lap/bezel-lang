module M;
import System;
class Program
  static method Longer(a: ReadOnlyArraySpan<int>, b: ReadOnlyArraySpan<int>): ReadOnlyArraySpan<int>
    if a.Length >= b.Length then return a; end if;
    return b;
  end Longer;
  public static method Main(): int
    var x: Array<int> := [1, 2, 3];
    var y: Array<int> := [4, 5];
    var s := Longer(x.AsReadOnlySpan(), y.AsReadOnlySpan());
    Console.WriteLine(s.Length);
    return 0;
  end Main;
end Program;
