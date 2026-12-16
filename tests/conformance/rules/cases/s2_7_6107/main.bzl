//! case: s2_7_6107
//! doc: spec
//! section: 2.7
//! title: a bare module-prefix segment that names no declaration is an error at that segment
//! rule: A prefix matching *no* import is an error at `A`
//! cites: 2.7
//! expect: reject
//! diagnostic: unresolved identifier
//! notes: Pins #10638; admitting twin: the chain-continues-module-path expression case.
module App;
import A.B;
public class Program
  public static method Main()
    var c := A;
    Console.WriteLine(c.ToString());
  end Main;
end Program;
