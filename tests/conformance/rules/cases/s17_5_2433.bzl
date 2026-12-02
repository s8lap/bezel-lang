//! case: s17_5_2433
//! doc: spec
//! section: 17.5
//! title: an entry of other type arguments than the receiver's K and V is rejected as the operand of in
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 5.1, 4.8
//! expect: reject
//! diagnostic: implicitly convertible
module Conf;

public class C
  public static method Main(): int
    var d := new Dictionary<int, int>(); d.Add(1, 2);
    var o := new Dictionary<int, string>(); o.Add(1, "x");
    for var e in o do Console.WriteLine(e in d); end for;
    return 0;
  end Main;
end C;
