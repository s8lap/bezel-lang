//! case: s21_4_9922
//! doc: spec
//! section: 21.4
//! title: a long? element into an int? annotation is rejected: the lift needs long to convert to
//!   int
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a present value
//!   converts by the underlying conversion, `null` converts to `null` (`int?` → `long?`)
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! notes: The lifting rule gives S? -> T? only where S converts to T implicitly; long never
//!   converts to int implicitly (5.1 table), so long? does not convert to int?. The accepting twin
//!   is the int? -> long? loop of the neighbouring case.
module Conf;
// trace: Array<long?> yields long?; the annotation int? needs long -> int, which 5.1 does not provide

public class Program
  public static method Main()
    var a := new Array<long?>();
    a.Add(5L);
    for var x: int? in a do
      Console.WriteLine(x ?? 0);
    end;
  end Main;
end Program;
