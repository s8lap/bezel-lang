module M;
import System;
public class P
  public static method Main(): int
    using var a := new Array<int>();
    a.Add(3);
    var pass: (Array<int>) -> Array<int> := lambda(o) => o;
    var f: (Array<int>) -> IEnumerable<int> := pass;
    do
      using var e := f(a);
      Console.WriteLine("got");
    end;
    Console.WriteLine(a.Count);
    return 0;
  end Main;
end P;
