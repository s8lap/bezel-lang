//! case: s14_2_5402
//! doc: spec
//! section: 14.2
//! title: a `where E: IGet<int>` bound reaches the record member and returns x + tag
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it, records and
//!   enums implementing it, interfaces extending it
//! cites: 28.1
//! expect: run
//! output: 2
//! issue: 10080
//! notes: R(tag: int) implements IGet<int>, so `DS<R>(r)` is admitted; `e.Get(1)` returns
//!   1 + tag = 1 + 1 = 2 on every iteration, and the last iteration prints 2.
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public record R(tag: int): IGet<int>
  public method Get(x: int): int
    return x + tag;
  end Get;
end R;
public class Prog
  static method DS<E>(e: E): int where E: IGet<int>
    return e.Get(1);
  end DS;
  public static method Main()
    for var i in 0..<200 do
      var r := new R(1);
      var s := DS<R>(r);
      if i = 199 then Console.WriteLine(s); end if;
    end for;
  end Main;
end Prog;
