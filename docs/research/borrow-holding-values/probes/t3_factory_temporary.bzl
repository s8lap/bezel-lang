// t1 through a generic factory call: the record is made in the callee over the same temporary.
module M;
import System;
record Bag<T>(Items: T);
class Program
  static method Make(): owned Array<int>
    var a := new Array<int>();
    a.Add(1); a.Add(2);
    return a;
  end Make;
  public static method Main(): int
    var wrap: (Array<int>) -> Bag<Array<int>> := lambda(xs) => new Bag<Array<int>>(xs);
    Console.WriteLine(wrap(Make()).Items[1]);
    return 0;
  end Main;
end Program;
