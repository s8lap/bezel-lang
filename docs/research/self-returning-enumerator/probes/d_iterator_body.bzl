module Conf;

public class CountUp: IEnumerable<int>
  private _limit: int;
  public constructor(limit: int) _limit := limit; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    for var i in 0..<_limit do
      yield return i;
    end for;
  end GetEnumerator;
end CountUp;

public class Program
  public static method Main()
    using var c := new CountUp(3);
    var n := 0;
    for var x in c do n := n + 1; end;
    Console.WriteLine($"first {n}");
    n := 0;
    for var x in c do n := n + 1; end;
    Console.WriteLine($"second {n}");
    for var x in new CountUp(2) do Console.WriteLine(x); end for;
  end Main;
end Program;
