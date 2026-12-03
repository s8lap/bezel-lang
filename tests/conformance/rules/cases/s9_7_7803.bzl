//! case: s9_7_7803
//! doc: spec
//! section: 9.7
//! title: a generic record instantiated at Array<int> built from a named local is admitted (#10181)
//! rule: bind the source to a named local
//! cites: 9.7
//! expect: run
//! stdout: 2
module Conf;

public record R<T>(V: T);

public class C
  public static method Main()
    var a: Array<int> := [500, 7];
    var r := new R<Array<int>>(a);
    Console.WriteLine(r.V.Count.ToString());
  end Main;
end C;
