//! case: s28_9_6707
//! doc: spec
//! section: 28.9
//! title: generic arrow bodies that throw instead of producing a function
//!   value leave no function value behind
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 17.12, 22.2
//! expect: run
//! output: 500
//! notes: Harvested from the rev-laneG-own review (harvest-now set).
module M;
class H
  public static method Fail<T>(t: T): (int)->int => throw new InvalidOperationException("x");
  public static method Ok<T>(t: T, c: bool): (int)->int => (if c then lambda(x: int) => x else throw new InvalidOperationException("y"));
end H;
class P
  public static method Main(): int
    var n := 0;
    for var i in 0 ..< 200 do
      try
        var f := H.Fail<int>(1);
        n := n + f(1);
      catch
        InvalidOperationException => do
          n := n + 1;
        end
      end try;
      try
        n := n + H.Ok<int>(1, i mod 2 = 0)(1);
      catch
        InvalidOperationException => do
          n := n + 2;
        end
      end try;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end P;
