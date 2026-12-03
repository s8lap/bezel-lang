//! case: s9_7_7801
//! doc: spec
//! section: 9.7
//! title: a generic record instantiated at int built from a literal argument is not borrow-bearing: admitted
//! rule: carrying at least one borrow of a non-runtime-managed reference type
//! cites: 9.7, 3.6
//! expect: run
//! stdout: 7
module Conf;

public record R<T>(V: T);

public class C
  public static method Main()
    var r := new R<int>(7);
    Console.WriteLine(r.V.ToString());
  end Main;
end C;
