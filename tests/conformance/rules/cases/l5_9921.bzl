//! case: l5_9921
//! doc: stdlib
//! section: 5
//! title: Concat accepts a Dictionary<string,int> argument on a Dictionary<string,int> receiver
//! rule: public method Concat(other: IEnumerable<T>): IEnumerable<T>;
//! cites: 5, 4.8
//! expect: run
//! stdout: 2
//! notes: Accepting twin of s12_9_9905 (identical entry types). Harvested from the #9451 review (a01_dict_same).
//!   Trace: one entry on each side, so the concatenation has 2 entries.
module Conf;

public class Program
  public static method Main()
    var d1 := new Dictionary<string, int>();
    var d2 := new Dictionary<string, int>();
    d1["a"] := 1;
    d2["b"] := 2;
    var r := d1.Concat(d2).ToArray();
    Console.WriteLine(r.Count);
  end Main;
end Program;
