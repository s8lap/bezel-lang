//! case: s14_2_5401
//! doc: spec
//! section: 14.2
//! title: a record reused through a `where E: IGet<string>` bound returns its field every call
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it, records and
//!   enums implementing it, interfaces extending it
//! cites: 28.9
//! expect: run
//! output: !!q
//!   !!q
//! issue: 10080
//! notes: R is a record implementing IGet<string>, so `DS<R>(r)` is admitted (the
//!   where-row). Get returns the record's own `tag`, which was built once as "!" + "!" +
//!   "q" = "!!q"; each of the 200 calls returns that string, so `last` is "!!q" after the
//!   loop and `r.tag` is still "!!q" (the record was not corrupted by 200 calls). Output:
//!   two lines "!!q".
module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public record R(tag: string): IGet<string>
  public method Get(x: string): string
    return tag;
  end Get;
end R;
public class Prog
  static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  public static method Main()
    var last := "q";
    var r := new R("!" + "!" + last);
    for var i in 0..<200 do
      last := DS<R>(r);
    end for;
    Console.WriteLine(last);
    Console.WriteLine(r.tag);
  end Main;
end Prog;
