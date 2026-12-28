module Conf;

public class CountUp: IEnumerable<int>, IEnumerator<int>
  private _limit: int;
  private _i: int := -1;
  public constructor(limit: int) _limit := limit; end constructor;
  public method GetEnumerator(): IEnumerator<int>
    return this;
  end GetEnumerator;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i < _limit;
  end MoveNext;
  destructor Console.WriteLine("closed"); end destructor;
  public property Current: int => _i;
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
    using var q := new CountUp(3).GetEnumerator();
    while q.MoveNext() do Console.WriteLine(q.Current); end while;
  end Main;
end Program;
