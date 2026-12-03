//! case: s14_2_5403
//! doc: spec
//! section: 14.2
//! title: a `where E: IGet<Box>` bound returns a fresh record through the bound member
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it, records and
//!   enums implementing it, interfaces extending it
//! cites: 28.1
//! expect: run
//! output: 2
//! issue: 10080
//! notes: Box(v) is a record implementing IGet<Box>, so `DS<Box>(r)` is admitted;
//!   `e.Get(new Box(1))` returns `new Box(x.v + 1)` = Box(2) (the receiver Box(0) is
//!   ignored), so `s.v` is 2 on the last iteration.
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public record Box(v: int): IGet<Box>
  public method Get(x: Box): Box
    return new Box(x.v + 1);
  end Get;
end Box;
public class Prog
  static method DS<E>(e: E): Box where E: IGet<Box>
    return e.Get(new Box(1));
  end DS;
  public static method Main()
    for var i in 0..<200 do
      var r := new Box(0);
      var s := DS<Box>(r);
      if i = 199 then Console.WriteLine(s.v); end if;
    end for;
  end Main;
end Prog;
