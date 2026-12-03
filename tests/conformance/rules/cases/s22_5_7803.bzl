//! case: s22_5_7803
//! doc: spec
//! section: 22.5
//! title: an owned parameter with a collection-literal default takes a fresh default and stores it (#8613)
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 22.3
//! expect: run
//! stdout: t=600
module Conf;

public class Holder
  private owned _xs: Array<int>;
  public constructor(owned xs: Array<int> := [4, 5, 6])
    _xs := xs;
  end;
  public method N(): int => _xs.Count;
end Holder;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      using var h := new Holder();
      t := t + h.N();
    end;
    Console.WriteLine($"t={t}");
    return 0;
  end Main;
end Program;
