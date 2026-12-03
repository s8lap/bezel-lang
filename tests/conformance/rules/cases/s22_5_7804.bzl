//! case: s22_5_7804
//! doc: spec
//! section: 22.5
//! title: omitted collection-literal defaults at virtual and interface calls are materialized at each call
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 15.4
//! expect: run
//! stdout: t=61200
module Conf;

public interface IS
  method Sum(n: int, xs: Array<int> := [1, 2, 3]): int;
end IS;

public class A: IS
  public virtual method Sum(n: int, xs: Array<int> := [1, 2, 3]): int
    return n + xs.Count;
  end Sum;
end A;

public class B: A
  public override method Sum(n: int, xs: Array<int> := [1, 2, 3]): int
    return n + xs.Count * 100;
  end Sum;
end B;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      var b: A := new B();
      var s: IS := new A();
      t := t + b.Sum(1) + s.Sum(2);
    end;
    Console.WriteLine($"t={t}");
    return 0;
  end Main;
end Program;
