//! case: s9_7_7802
//! doc: spec
//! section: 9.7
//! title: a generic record at string built from a literal argument is not borrow-bearing: admitted
//! rule: carrying at least one borrow of a non-runtime-managed reference type
//! cites: 9.7, 3.6
//! expect: run
//! stdout: hi
module Conf;

public record R<T>(V: T);

public class C
  public static method Main()
    var r := new R<string>("hi");
    Console.WriteLine(r.V);
  end Main;
end C;
