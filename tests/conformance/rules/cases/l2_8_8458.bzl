//! case: l2_8_8458
//! doc: stdlib
//! section: 2.8
//! title: every primitive and string is admitted at a class bound spelled with its own type
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: run
//! output: ok
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Admitting control: the refusal of a primitive at another stdlib type's bound must not narrow the standard library's own conformances.
module Conf;
// trace: int at IComparable<int>, decimal at IComparable<decimal>, char at IComparable<char>, double at IEquatable<double>, string at IEquatable<string>, bool at IEquatable<bool>: each is the type's own conformance (stdlib 2.8, 2.9), so all six namings are admitted and Main prints ok.
public class AtInt<T> where T: IComparable<int>
end AtInt;
public class AtDecimal<T> where T: IComparable<decimal>
end AtDecimal;
public class AtChar<T> where T: IComparable<char>
end AtChar;
public class AtDouble<T> where T: IEquatable<double>
end AtDouble;
public class AtString<T> where T: IEquatable<string>
end AtString;
public class AtBool<T> where T: IEquatable<bool>
end AtBool;
public class Program
  public static method Main()
    var a := new AtInt<int>();
    var b := new AtDecimal<decimal>();
    var c := new AtChar<char>();
    var d := new AtDouble<double>();
    var e := new AtString<string>();
    var f := new AtBool<bool>();
    Console.WriteLine("ok");
  end Main;
end Program;
