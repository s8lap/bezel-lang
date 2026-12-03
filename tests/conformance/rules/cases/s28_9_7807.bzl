//! case: s28_9_7807
//! doc: spec
//! section: 28.9
//! title: a string local added to an Array<Object> and used after the add stays valid (#10185)
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 1980
module Conf;

class Program
  public static method Main(): int
    var acc := 0;
    var arr := new Array<Object>();
    for var i in 0..<200 do
      var p := "p" + i.ToString();
      arr.Add(p);
      arr.Add("lit");
      acc := acc + p.Length;
    end for;
    for var e in arr do acc := acc + e.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
