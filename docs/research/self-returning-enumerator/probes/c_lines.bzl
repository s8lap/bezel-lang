module Conf;

public class Reader
  private _n: int := 0;
  public constructor() end constructor;
  public method Next(): string?
    _n := _n + 1;
    if _n > 2 then return null; end if;
    return $"line {_n}";
  end Next;
  public method Lines(): IEnumerable<string>
    var s := Next();
    while s <> null do
      yield return s;
      s := Next();
    end while;
  end Lines;
  destructor Console.WriteLine("reader closed"); end destructor;
end Reader;

public class Program
  static method LinesOf(owned r: Reader): IEnumerable<string>
    for var s in r.Lines() do
      yield return s;
    end for;
  end LinesOf;

  public static method Main()
    using var r := new Reader();
    for var s in r.Lines() do Console.WriteLine(s); end for;
    for var s in LinesOf(new Reader()) do Console.WriteLine(s); end for;
  end Main;
end Program;
