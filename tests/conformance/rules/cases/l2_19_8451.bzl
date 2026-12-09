//! case: l2_19_8451
//! doc: stdlib
//! section: 2.19
//! title: the numeric tower and char are admitted at the stdlib's own static-abstraction bounds
//! rule: Conformances: `byte`, `sbyte`, `short`, `ushort`, `int`, `uint`, `long`, `ulong`, `float`, `double`, `decimal` conform to all three; `char` to `ISteppable<char>` and `IParsable<char>`.
//! cites: 2.8
//! expect: run
//! output: ok
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Admitting control: the comparison-pair refusal must not disturb the compiler-provided static-abstraction conformances.
module Conf;
// trace: int conforms to INumber<int> and IParsable<int>, long to INumber<long>, char to ISteppable<char> (stdlib 2.19 Conformances), so the four namings are admitted and Main prints ok.
public class AtNumber<T> where T: INumber<int>
end AtNumber;
public class AtNumberLong<T> where T: INumber<long>
end AtNumberLong;
public class AtParsable<T> where T: IParsable<int>
end AtParsable;
public class AtSteppable<T> where T: ISteppable<char>
end AtSteppable;
public class Program
  public static method Main()
    var a := new AtNumber<int>();
    var b := new AtNumberLong<long>();
    var c := new AtParsable<int>();
    var d := new AtSteppable<char>();
    Console.WriteLine("ok");
  end Main;
end Program;
