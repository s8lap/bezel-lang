module Conf;

public class CountUp: IEnumerator<int>
  private _limit: int;
  private _i: int := -1;
  public constructor(limit: int) _limit := limit; end constructor;
  public method GetEnumerator(): CountUp
    return this;
  end GetEnumerator;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i < _limit;
  end MoveNext;
  public property Current: int => _i;
  destructor Console.WriteLine("closed"); end destructor;
end CountUp;

public class Program
  public static method Main()
    using var c := new CountUp(2);
    for var x in c do Console.WriteLine(x); end;
    Console.WriteLine("after");
  end Main;
end Program;
